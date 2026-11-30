// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright The XCSoar Project

#pragma once

#include "net/client/auth/DeviceFlow.hpp"

#include <optional>
#include <string>
#include <string_view>

class MaskedIcon;

/**
 * Show the device code until the pilot approves, denies, or closes.
 *
 * #service is a brand, not translated. #token_url is a C string.
 * #client_id and #mark must outlive the call. A null #mark draws
 * the default centre.
 *
 * @return the granted token, or none when the dialog closes without one
 */
[[nodiscard]] std::optional<Net::Client::Auth::DeviceFlow>
RunDeviceSignIn(const char *service, const char *token_url,
                std::string_view client_id, std::string authorize_url,
                std::string authorize_form,
                const MaskedIcon *mark = nullptr) noexcept;
