// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "MenuData.hpp"

#include <cstdlib>
#include <utility>

void
Menu::Clear() noexcept
{
  for (auto &i : items)
    i.Clear();
}

void
Menu::Add(const char *label, unsigned location, unsigned event_id) noexcept
{
  if (location >= items.size())
    return;

  MenuItem &item = items[location];

  item.label = label;
  item.event = event_id;
}

void
Menu::Set(unsigned location, const MenuItem &item) noexcept
{
  if (location >= items.size())
    return;

  items[location] = item;
}

void
Menu::Exchange(unsigned a, unsigned b) noexcept
{
  if (a == b || a >= items.size() || b >= items.size())
    return;

  std::swap(items[a], items[b]);
}

int
Menu::FindByEvent(unsigned event) const noexcept
{
  for (std::size_t i = 0; i < items.size(); ++i)
    if (items[i].event == event)
      return i;

  return -1;
}

void
Menu::ApplyOrder(const char *order) noexcept
{
  if (order == nullptr || *order == '\0')
    return;

  unsigned slots[MAX_ITEMS];
  MenuItem defined[MAX_ITEMS];
  unsigned n = 0;
  for (unsigned i = 0; i < MAX_ITEMS; ++i) {
    if (!items[i].IsDefined())
      continue;
    slots[n] = i;
    defined[n] = items[i];
    ++n;
  }
  if (n == 0)
    return;

  bool used[MAX_ITEMS] = {};
  MenuItem next[MAX_ITEMS];
  unsigned n_next = 0;

  const char *p = order;
  while (*p != '\0' && n_next < n) {
    char *end = nullptr;
    const unsigned event = std::strtoul(p, &end, 10);
    if (end == p)
      break;

    for (unsigned j = 0; j < n; ++j) {
      if (!used[j] && defined[j].event == event) {
        next[n_next++] = defined[j];
        used[j] = true;
        break;
      }
    }

    p = *end == ',' ? end + 1 : end;
  }

  for (unsigned j = 0; j < n; ++j)
    if (!used[j])
      next[n_next++] = defined[j];

  for (unsigned j = 0; j < n; ++j)
    Set(slots[j], next[j]);
}
