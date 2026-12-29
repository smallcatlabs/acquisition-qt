// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2015 Ilya Zhuravlev

#pragma once

#include <chrono>

// pathofexile.com can be very slow to answer a forum request.
constexpr std::chrono::milliseconds kEditThreadTimeout = std::chrono::minutes(5);
constexpr std::chrono::milliseconds kImgurUploadTimeout = std::chrono::seconds(10);
// The artwork's service makes a picture of a sheet when it is asked for one
// (GameArtwork), and sends nothing until it has.
constexpr std::chrono::milliseconds kArtworkTimeout = std::chrono::minutes(1);
constexpr std::chrono::milliseconds kPoeApiTimeout = std::chrono::seconds(10);
// A request to the OAuth token endpoint. Longer than kPoeApiTimeout: the
// server may honour a refresh and rotate the refresh token, and an answer
// abandoned after that leaves a refresh token stored that no longer works.
constexpr std::chrono::milliseconds kOAuthTokenTimeout = std::chrono::seconds(30);
