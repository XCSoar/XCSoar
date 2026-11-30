// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Audio/Features.hpp"
#include "Audio/Sound.hpp"
#include "util/StringCompare.hxx"

#include <atomic>
#include <cstring>

#ifdef ANDROID
#include "Android/Main.hpp"
#include "Android/SoundUtil.hpp"
#include "Android/Context.hpp"
#endif

#ifdef __APPLE__
#include <TargetConditionals.h>
#if TARGET_OS_IPHONE
#include "Apple/SoundUtil.hpp"
#endif
#endif

#if defined(HAVE_PCM_PLAYER)
#include "GlobalPCMResourcePlayer.hpp"
#include "PCMResourcePlayer.hpp"
#elif defined(_WIN32)
// On Windows without SDL we use sndPlaySound
#include "ResourceLoader.hpp"
#include <mmsystem.h>
#endif

static std::atomic<unsigned> voice_volume{100};
static std::atomic<unsigned> warning_volume{100};

/** Short UI beeps. Spoken clips, including a sequence, use the voice gain. */
static bool
IsWarningSound(const char *name) noexcept
{
  if (strstr(name, ".wav") != nullptr)
    return true;

  static constexpr const char *beeps[] = {
    "IDR_FAIL",
    "IDR_INSERT",
    "IDR_REMOVE",
    "IDR_WAV_BEEPBWEEP",
    "IDR_WAV_CLEAR",
    "IDR_WAV_DRIP",
  };
  for (const char *beep : beeps)
    if (StringIsEqual(name, beep))
      return true;
  return false;
}

static unsigned
VolumeFor(const char *name) noexcept
{
  return IsWarningSound(name) ? warning_volume.load() : voice_volume.load();
}

void
SetVolumes(unsigned voice_percent, unsigned warning_percent) noexcept
{
  voice_volume = voice_percent;
  warning_volume = warning_percent;
#ifdef ANDROID
  SoundUtil::SetVolumes(voice_percent, warning_percent);
#endif
}

bool
PlayResource(const char *resource_name)
{
#ifdef ANDROID

  if (strstr(resource_name, ".wav"))
    return SoundUtil::PlayExternal(Java::GetEnv(), context->Get(), resource_name);
  return SoundUtil::Play(Java::GetEnv(), context->Get(), resource_name);

#elif defined(__APPLE__) && TARGET_OS_IPHONE

  return SoundUtil::Play(resource_name, VolumeFor(resource_name));

#elif defined(HAVE_PCM_PLAYER)

  if (nullptr == pcm_resource_player)
    return false;

  return pcm_resource_player->PlayResource(resource_name,
                                           VolumeFor(resource_name));

#elif defined(_WIN32)

  if (strstr(resource_name, TEXT(".wav")))
    return sndPlaySound(resource_name, SND_ASYNC | SND_NODEFAULT);

  ResourceLoader::Data data = ResourceLoader::Load(resource_name, "WAVE");
  return data.data() != nullptr &&
    sndPlaySound((LPCTSTR)data.data(), SND_MEMORY | SND_ASYNC | SND_NODEFAULT);

#else
  return false;
#endif
}

bool
PlayResources(std::span<const char *const> resource_names)
{
#ifdef ANDROID

  return SoundUtil::PlaySequence(Java::GetEnv(), context->Get(),
                                 resource_names);

#elif defined(__APPLE__) && TARGET_OS_IPHONE

  return SoundUtil::PlaySequence(resource_names, voice_volume.load());

#elif defined(HAVE_PCM_PLAYER)

  if (nullptr == pcm_resource_player)
    return false;

  return pcm_resource_player->PlayResources(resource_names,
                                            voice_volume.load());

#else
  (void)resource_names;
  return false;
#endif
}
