// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QString>

#include <utility>

// A token of the login. It has no formatter and converts to nothing, so a log
// line that names one does not compile (#591). Do not add either: the value
// leaves through reveal(), and what is revealed must not reach the log.
class Credential
{
public:
    Credential() = default;
    explicit Credential(QString value)
        : m_value(std::move(value))
    {}

    QString reveal() const { return m_value; }
    bool isEmpty() const { return m_value.isEmpty(); }

    bool operator==(const Credential &) const = default;

private:
    QString m_value;
};
