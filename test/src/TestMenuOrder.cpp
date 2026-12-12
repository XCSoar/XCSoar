// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#include "Menu/MenuData.hpp"
#include "TestUtil.hpp"

static MenuItem
Item(unsigned event) noexcept
{
  MenuItem item;
  item.label = "x";
  item.event = event;
  return item;
}

static void
Fill(Menu &menu, unsigned a, unsigned b, unsigned c) noexcept
{
  menu.Clear();
  menu.Set(0, Item(a));
  menu.Set(1, Item(b));
  menu.Set(2, Item(c));
}

static bool
Is(const Menu &menu, unsigned a, unsigned b, unsigned c) noexcept
{
  return menu[0].event == a && menu[1].event == b && menu[2].event == c;
}

int
main()
{
  plan_tests(6);

  Menu menu;
  Fill(menu, 1, 2, 3);

  /* An unknown id and a repeat must not drop a button.  Buttons the
     list does not mention keep their relative order. */
  menu.ApplyOrder("9,2,2,1");
  ok1(Is(menu, 2, 1, 3));

  Fill(menu, 1, 2, 3);
  menu.ApplyOrder("3");
  ok1(Is(menu, 3, 1, 2));

  /* The same event list applied twice leaves the order alone. */
  menu.ApplyOrder("3,1,2");
  ok1(Is(menu, 3, 1, 2));
  menu.ApplyOrder("3,1,2");
  ok1(Is(menu, 3, 1, 2));

  menu.ApplyOrder("");
  ok1(Is(menu, 3, 1, 2));

  /* Undefined slots stay put.  Defined ones are rewritten in place. */
  menu.Clear();
  menu.Set(0, Item(1));
  menu.Set(2, Item(2));
  menu.ApplyOrder("2,1");
  ok1(menu[0].event == 2 && !menu[1].IsDefined() && menu[2].event == 1);

  return exit_status();
}
