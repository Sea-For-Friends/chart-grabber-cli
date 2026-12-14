// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Chart Grabber contributors. Derived from SAS.Planet, Copyright (C) 2007-Present,
// SAS.Planet development team; modified.

#pragma once
// Ports: nothing. NEW code, no legacy unit: the `*.source.json` source definition presented to ZmpInfo as
// the container of a ZMP. Read-only.
//
// Children: "params.txt" (an ini with a [PARAMS] section carrying the key mapping) and "EmptyTiles"
// (the decoded `emptyTiles` samples); binary("GetUrlScript.js") is the script text, which
// TileDownloadSubsystem hands to the JavaScript factory.
//
// A member of the file that the format does not know is skipped unread and its path is kept in skippedKeys();
// a name that differs from a known one only in letter case is an error.

#include "cg/core/config_provider.h"
#include "cg/core/result.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <memory>

namespace cg::maptype {

class SourceJsonContainer final : public core::IConfigProvider {
public:
    // True for a file name ending `.source.json` (ASCII case-insensitive).
    [[nodiscard]] static bool isSourceJsonName(const QString& name);

    // Reads and parses the file; the error text names the key.
    [[nodiscard]] static core::Result<std::shared_ptr<const SourceJsonContainer>>
    load(const QString& filePath);

    // `bytes` is the file content; `folder` is where `script.file` is resolved.
    [[nodiscard]] static core::Result<std::shared_ptr<const SourceJsonContainer>>
    parse(const QByteArray& bytes, const QString& folder);

    [[nodiscard]] core::IConfigProviderPtr subItem(QStringView id) const override;
    [[nodiscard]] QVariant value(QStringView id) const override;
    [[nodiscard]] QByteArray binary(QStringView id) const override;
    [[nodiscard]] QStringList subItemNames() const override;
    [[nodiscard]] QStringList valueNames() const override;

    SourceJsonContainer(core::IConfigProviderPtr params, core::IConfigProviderPtr emptyTiles,
                        QByteArray script, bool hasScript, QStringList skippedKeys = {});

    // Paths of the skipped members ("bounds", "snapshot.step"), sorted ordinally; all of them.
    [[nodiscard]] const QStringList& skippedKeys() const { return skippedKeys_; }

private:
    core::IConfigProviderPtr params_;
    core::IConfigProviderPtr emptyTiles_; // null when no samples
    QByteArray script_;
    bool hasScript_;
    QStringList skippedKeys_;
};

// `"a", "b", and 2 more`: at most 10 names quoted, `"` and characters below U+0020 shown as `?`.
[[nodiscard]] QString skippedKeyList(const QStringList& names);

} // namespace cg::maptype
