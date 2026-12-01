// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Cache.hpp"
#include "ui/canvas/Font.hpp"
#include "util/StaticCache.hxx"
#include "util/StringCompare.hxx"
#include "util/StringAPI.hxx"
#include "util/UTF8.hpp"

#ifdef ENABLE_OPENGL
#include "ui/canvas/opengl/Texture.hpp"
#include "ui/canvas/opengl/Debug.hpp"
#else
#include "thread/Mutex.hxx"
#endif

#ifndef NDEBUG
#include "LogFile.hpp"
#include "time/PeriodClock.hpp"
#endif

#include <cstring>
#include <string_view>
#include <cassert>
#include <memory>

/**
 * A key type for the Cache template class.  It can be operated in two
 * modes: the zero-allocation mode is used by default; it stores a
 * pointer to the original string.  A key that is used to actually
 * store the element must contain a copy of the string, just in case
 * the original string goes out of scope.  The method Allocate()
 * creates that copy.
 */
struct TextCacheKey {
  const Font *font;
  std::string_view text;
  char *allocated;

  TextCacheKey(const TextCacheKey &other) = delete;

  TextCacheKey(TextCacheKey &&other) noexcept
    :font(other.font),
     text(other.text), allocated(other.allocated) {
    other.allocated = nullptr;
  }

  TextCacheKey(const Font &_font, std::string_view _text) noexcept
    :font(&_font), text(_text), allocated(nullptr) {}

  ~TextCacheKey() noexcept {
    free(allocated);
  }

  /**
   * Copy the "text" attribute.  This must be called before inserting
   * this key into the #Cache.
   */
  bool Allocate() noexcept {
    assert(allocated == nullptr);

    const auto s = text.size();
    allocated = (char *) malloc(s + 1);
    if (allocated == nullptr)
      return false;
    text.copy(allocated, s);
    allocated[s] = '\0';
    text = {allocated, s};
    return true;
  }

  TextCacheKey &operator=(const TextCacheKey &other) = delete;

  TextCacheKey &operator=(TextCacheKey &&other) noexcept {
    font = other.font;
    text = other.text;
    std::swap(allocated, other.allocated);
    return *this;
  }

  [[gnu::pure]]
  bool operator==(const TextCacheKey &other) const noexcept {
    return font == other.font && text == other.text;
  }

  struct StringHash {
    [[gnu::pure]]
    size_t operator()(std::string_view s) const noexcept {
      /* code copied from libstdc++ backward/hash_fun.h */
      unsigned long __h = 0;
      for (const auto ch : s)
        __h = 5 * __h + ch;
      return size_t(__h);
    }
  };

  struct Hash {
    StringHash string_hash;

    [[gnu::pure]]
    size_t operator()(const TextCacheKey &key) const noexcept {
      return (size_t)(const void *)key.font
        ^ string_hash(key.text);
    }
  };
};

struct RenderedText {
#ifdef ENABLE_OPENGL
  std::unique_ptr<GLTexture> texture;
#else
  std::unique_ptr<uint8_t[]> data;
  PixelSize size;
#endif

  RenderedText(const RenderedText &other) = delete;

#ifdef ENABLE_OPENGL
  RenderedText(std::unique_ptr<GLTexture> &&_texture) noexcept
    :texture(std::move(_texture)) {}
#else
  RenderedText(PixelSize _size, std::unique_ptr<uint8_t[]> &&_data) noexcept
    :data(std::move(_data)), size(_size) {}
#endif

  RenderedText &operator=(const RenderedText &other) = delete;

  RenderedText(RenderedText &&other) noexcept = default;
  RenderedText &operator=(RenderedText &&other) noexcept = default;

  operator TextCache::Result() const noexcept {
#ifdef ENABLE_OPENGL
    return texture.get();
#else
    return { data.get(), size.width, size };
#endif
  }

  [[gnu::pure]]
  PixelSize GetSize() const noexcept {
#ifdef ENABLE_OPENGL
    return texture->GetSize();
#else
    return size;
#endif
  }
};

#ifndef ENABLE_OPENGL
/**
 * Without OpenGL, this library is accessed from DrawThread and UI
 * thread, therefore we need to protect it.
 */
static Mutex text_cache_mutex;
#endif

static StaticCache<TextCacheKey, PixelSize, 1024u, 701u, TextCacheKey::Hash> size_cache;
static StaticCache<TextCacheKey, RenderedText, 1000u, 997u, TextCacheKey::Hash> text_cache;

#ifdef ENABLE_OPENGL
static unsigned texture_generation;

[[nodiscard]]
static std::unique_ptr<GLTexture>
RenderTexture(const Font &font, std::string_view text) noexcept
{
#if defined(USE_FREETYPE) || defined(USE_APPKIT) || defined(USE_UIKIT)
  const PixelSize size = font.TextSize(text);
  const std::size_t buffer_size = Font::BufferSize(size);
  if (buffer_size == 0)
    return {};

  std::unique_ptr<uint8_t[]> buffer{new uint8_t[buffer_size]};
  font.Render(text, size, buffer.get());
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  return std::make_unique<GLTexture>(GL_ALPHA, size,
                                     GL_ALPHA, GL_UNSIGNED_BYTE,
                                     buffer.get());
#elif defined(ANDROID)
  return font.TextTextureGL(text);
#else
#error No font renderer
#endif
}

unsigned
TextCache::GetGeneration() noexcept
{
  return texture_generation;
}

std::unique_ptr<GLTexture>
TextCache::CreateTexture(const Font &font,
                         std::string_view text) noexcept
{
#ifdef _WIN32
  assert(GetCurrentThreadId() == OpenGL::thread);
#else
  assert(pthread_equal(pthread_self(), OpenGL::thread));
#endif
  assert(font.IsDefined());

  if (text.empty())
    return {};

  return RenderTexture(font, text);
}
#endif

#ifndef NDEBUG
static constexpr auto TEXT_CACHE_STATS_PERIOD = std::chrono::seconds{2};
static constexpr unsigned MISS_SAMPLE_N = 8;
static constexpr unsigned MISS_SAMPLE_CHARS = 40;

struct TextCacheStatsState {
  PeriodClock log_clock;
  unsigned get_hits = 0;
  unsigned get_misses = 0;
  unsigned puts = 0;
  unsigned evicts = 0;
  unsigned size_hits = 0;
  unsigned size_misses = 0;
  unsigned size_puts = 0;
  unsigned size_evicts = 0;
  unsigned flush_count = 0;
  char miss_samples[MISS_SAMPLE_N][MISS_SAMPLE_CHARS]{};
  unsigned miss_sample_i = 0;
  unsigned miss_sample_n = 0;

  void NoteMiss(std::string_view text) noexcept {
    char *slot = miss_samples[miss_sample_i];
    const std::size_t n =
      TruncateStringUTF8(text, MISS_SAMPLE_CHARS - 1);
    std::memcpy(slot, text.data(), n);
    slot[n] = '\0';
    miss_sample_i = (miss_sample_i + 1) % MISS_SAMPLE_N;
    if (miss_sample_n < MISS_SAMPLE_N)
      ++miss_sample_n;
  }

  void ResetPeriod() noexcept {
    get_hits = get_misses = puts = evicts = 0;
    size_hits = size_misses = size_puts = size_evicts = 0;
    miss_sample_i = 0;
    miss_sample_n = 0;
  }

  void MaybeLog(bool text_full, bool size_full) noexcept {
    if (!log_clock.CheckUpdate(TEXT_CACHE_STATS_PERIOD))
      return;

    const unsigned gets = get_hits + get_misses;
    const unsigned sizes = size_hits + size_misses;
    const double hit_pct =
      gets > 0 ? 100.0 * get_hits / gets : 0;
    const double size_hit_pct =
      sizes > 0 ? 100.0 * size_hits / sizes : 0;

    LogFmt("TextCache: {:.1f}s get hit/miss={}/{} ({:.0f}%) "
           "put={} evict={} full={}  size hit/miss={}/{} ({:.0f}%) "
           "put={} evict={} full={}  flush={}",
           std::chrono::duration<double>(TEXT_CACHE_STATS_PERIOD).count(),
           get_hits, get_misses, hit_pct,
           puts, evicts, text_full ? 1 : 0,
           size_hits, size_misses, size_hit_pct,
           size_puts, size_evicts, size_full ? 1 : 0,
           flush_count);

    if (miss_sample_n > 0) {
      /* oldest first within the current window */
      const unsigned start =
        miss_sample_n < MISS_SAMPLE_N
          ? 0
          : miss_sample_i;
      for (unsigned i = 0; i < miss_sample_n; ++i) {
        const unsigned idx = (start + i) % MISS_SAMPLE_N;
        LogFmt("TextCache: miss sample: \"{}\"",
               miss_samples[idx]);
      }
    }

    flush_count = 0;
    ResetPeriod();
  }
};

static TextCacheStatsState text_cache_stats;
#endif

PixelSize
TextCache::GetSize(const Font &font, std::string_view text) noexcept
{
#ifndef ENABLE_OPENGL
  const std::lock_guard lock{text_cache_mutex};
#endif

  TextCacheKey key(font, text);
  if (const PixelSize *cached = size_cache.Get(key)) {
#ifndef NDEBUG
    ++text_cache_stats.size_hits;
    text_cache_stats.MaybeLog(text_cache.IsFull(),
                              size_cache.IsFull());
#endif
    return *cached;
  }

#ifndef NDEBUG
  ++text_cache_stats.size_misses;
#endif

  PixelSize size = font.TextSize(text);

  if (key.Allocate()) {
#ifndef NDEBUG
    if (size_cache.IsFull())
      ++text_cache_stats.size_evicts;
    ++text_cache_stats.size_puts;
#endif
    size_cache.Put(std::move(key), size);
  }
#ifndef NDEBUG
  text_cache_stats.MaybeLog(text_cache.IsFull(),
                            size_cache.IsFull());
#endif
  return size;
}

PixelSize
TextCache::LookupSize(const Font &font, std::string_view text) noexcept
{
#ifndef ENABLE_OPENGL
  const std::lock_guard lock{text_cache_mutex};
#endif

  if (text.empty())
    return {};

  TextCacheKey key(font, text);
  const RenderedText *cached = text_cache.Get(key);
  if (cached == nullptr)
    return {};

  return cached->GetSize();
}

TextCache::Result
TextCache::Get(const Font &font, std::string_view text) noexcept
{
#ifdef ENABLE_OPENGL
#ifdef _WIN32
  assert(GetCurrentThreadId() == OpenGL::thread);
#else
  assert(pthread_equal(pthread_self(), OpenGL::thread));
#endif
#endif
  assert(font.IsDefined());

  if (text.empty())
    return nullptr;

  TextCacheKey key(font, text);

  /* look it up */

#ifndef ENABLE_OPENGL
  const std::lock_guard lock{text_cache_mutex};
#endif

  if (const RenderedText *cached = text_cache.Get(key)) {
#ifndef NDEBUG
    ++text_cache_stats.get_hits;
    text_cache_stats.MaybeLog(text_cache.IsFull(),
                              size_cache.IsFull());
#endif
    return *cached;
  }

#ifndef NDEBUG
  ++text_cache_stats.get_misses;
  text_cache_stats.NoteMiss(text);
#endif

  /* render the text into a OpenGL texture */

#ifdef ENABLE_OPENGL
  auto texture = RenderTexture(font, text);
  if (!texture)
    return nullptr;

  RenderedText rt{std::move(texture)};
#elif defined(USE_FREETYPE) || defined(USE_APPKIT) || defined(USE_UIKIT)
  std::string_view text2 = text;
  PixelSize size = font.TextSize(text2);
  size_t buffer_size = Font::BufferSize(size);
  if (buffer_size == 0)
    return nullptr;

  std::unique_ptr<uint8_t[]> buffer{new uint8_t[buffer_size]};
  font.Render(text2, size, buffer.get());
  RenderedText rt(size, std::move(buffer));
#else
#error No font renderer
#endif

  Result result = rt;

  if (key.Allocate()) {
#ifndef NDEBUG
    if (text_cache.IsFull())
      ++text_cache_stats.evicts;
    ++text_cache_stats.puts;
#endif
    text_cache.Put(std::move(key), std::move(rt));
  }

#ifndef NDEBUG
  text_cache_stats.MaybeLog(text_cache.IsFull(),
                            size_cache.IsFull());
#endif

  /* done */

  return result;
}

void
TextCache::Flush() noexcept
{
#ifdef ENABLE_OPENGL
#ifdef _WIN32
  assert(GetCurrentThreadId() == OpenGL::thread);
#else
  assert(pthread_equal(pthread_self(), OpenGL::thread));
#endif
#endif

#ifndef ENABLE_OPENGL
  const std::lock_guard lock{text_cache_mutex};
#endif

#ifdef ENABLE_OPENGL
  ++texture_generation;
#endif

#ifndef NDEBUG
  ++text_cache_stats.flush_count;
#endif

  size_cache.Clear();
  text_cache.Clear();
}
