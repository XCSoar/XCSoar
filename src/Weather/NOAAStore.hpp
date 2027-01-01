// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "METAR.hpp"
#include "ParsedMETAR.hpp"
#include "TAF.hpp"

#include <list>

class NOAAStore
{
public:
  struct Item
  {
    char code[5];

    bool metar_available;
    bool parsed_metar_available;
    bool taf_available;

    METAR metar;
    ParsedMETAR parsed_metar;
    TAF taf;

    /**
     * Returns the four letter code as a char string.  This may
     * return a pointer to a static buffer, and consecutive calls
     * (even with different objects) may Invalidate the previous
     * return value.  May be called only from the main thread.
     */
    const char *GetCodeT() const {
      return code;
    }
  };

  typedef std::list<Item> StationContainer;

  StationContainer stations;

  /**
   * Maximum number of stations.  The map draws an icon for each
   * station on every paint, so the list must stay bounded.
   */
  static constexpr unsigned MAX_STATIONS = 20;

public:
  /**
   * Load stations from a comma-separated list, up to MAX_STATIONS.
   */
  bool LoadFromString(const char *string);
  bool LoadFromProfile();
  void SaveToProfile();

  typedef StationContainer::iterator iterator;
  typedef StationContainer::const_iterator const_iterator;

  iterator begin() {
    return stations.begin();
  }

  iterator end() {
    return stations.end();
  }

  const_iterator begin() const {
    return stations.begin();
  }

  const_iterator end() const {
    return stations.end();
  }

  void erase(iterator i) {
    stations.erase(i);
  }

  /**
   * Check if the four letter code is valid (ASCII letters or digits).
   */
  static bool IsValidCode(const char *code);

  /**
   * Add a station to the set of stations for which
   * weather information should be downloaded.  At most MAX_STATIONS
   * stations are stored; nothing is added when the list is full.
   * @param code Four letter ICAO-style code; stored upper-case
   * @return Iterator to the new station, or end() when the list is full
   */
  iterator AddStation(const char *code);

  /**
   * Returns the amount of stations in the array
   * @return The amount of stations in the array
   */
  [[gnu::pure]]
  unsigned Count() const {
    return std::distance(begin(), end());
  }

  [[gnu::pure]]
  bool full() const noexcept {
    return stations.size() >= MAX_STATIONS;
  }
};
