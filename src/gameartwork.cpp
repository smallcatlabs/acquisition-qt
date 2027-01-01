// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "gameartwork.h"

#include <QFileInfo>
#include <QImageReader>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QPixmapCache>
#include <QTemporaryDir>
#include <QTransform>

#include <QCoroNetworkReply>

#include <memory>
#include <utility>
#include <vector>

#include "replytimeout.h"
#include "util/networkmanager.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep

namespace {

    // The game's index of its interface art. A line names an image, the
    // sheet it is in, and its left, top, right and bottom pixel there:
    //   "Art/2DArt/UIImages/InGame/X" "Art/Textures/.../16.dds" 8 1790 54 1844
    constexpr const char *INDEX_URL = "https://ggpk.exposed/poe1/Art/UIImages1.txt";
    constexpr const char *SHEET_URL = "https://image.ggpk.exposed/poe1/%1?format=png";
    constexpr const char *NAME_PREFIX = "Art/2DArt/UIImages/InGame/";

    // The game's sockets fill their image; the tooltip's leave this much of
    // a slot free on each side.
    constexpr int SOCKET_MARGIN = 6;

    // The game's name of each image, by the application's file.
    std::map<QString, QString> gameNames()
    {
        std::map<QString, QString> names{
            {"sockets/Socket_S.png", "ItemsSocketRed"},
            {"sockets/Socket_D.png", "ItemsSocketGreen"},
            {"sockets/Socket_I.png", "ItemsSocketBlue"},
            {"sockets/Socket_G.png", "ItemsSocketWhite"},
            {"sockets/Socket_A.png", "AbyssSocket"},
            {"sockets/Socket_Link_Horizontal.png", "ItemsSocketConnection"},
            {"sockets/Socket_Link_Vertical.png", "ItemsSocketConnection"},
            {"symbols/ShaperSymbol.png", "ShaperItemSymbol"},
            {"symbols/ElderSymbol.png", "ElderItemSymbol"},
            {"symbols/CrusaderSymbol.png", "CrusaderItemSymbol"},
            {"symbols/RedeemerSymbol.png", "EyrieItemSymbol"},
            {"symbols/HunterSymbol.png", "BasiliskItemSymbol"},
            {"symbols/WarlordSymbol.png", "JudicatorItemSymbol"},
            {"symbols/SynthesisedSymbol.png", "SynthesisedItemSymbol"},
            {"symbols/FracturedSymbol.png", "FracturedItemSymbol"},
            {"symbols/SearingExarchSymbol.png", "CleansingFireItemSymbol"},
            {"symbols/EaterOfWorldsSymbol.png", "TangledItemSymbol"},
        };
        for (const QFileInfo &file : QDir(":/headers").entryInfoList(QDir::Files)) {
            names.emplace("headers/" + file.fileName(), "ItemsHeader" + file.baseName());
        }
        for (const QFileInfo &file : QDir(":/separators").entryInfoList(QDir::Files)) {
            names.emplace("separators/" + file.fileName(), "Items" + file.baseName());
        }
        return names;
    }

    struct Place
    {
        QString sheet;
        QRect rect;
    };

    std::map<QString, Place> readIndex(const QByteArray &index)
    {
        std::map<QString, Place> places;
        for (const QByteArray &line : index.split('\n')) {
            if (!line.startsWith('"' + QByteArray(NAME_PREFIX))) {
                continue;
            }
            const QList<QByteArray> quoted = line.split('"');
            if (quoted.size() != 5) {
                continue;
            }
            const QList<QByteArray> corners = quoted[4].simplified().split(' ');
            if (corners.size() != 4) {
                continue;
            }
            places.emplace(QString::fromUtf8(quoted[1].sliced(qstrlen(NAME_PREFIX))),
                           Place{QString::fromUtf8(quoted[3]),
                                 QRect(QPoint(corners[0].toInt(), corners[1].toInt()),
                                       QPoint(corners[2].toInt(), corners[3].toInt()))});
        }
        return places;
    }

    // The game's image as the tooltip draws `file`: as large as the
    // application's own, and turned where that one stands upright.
    QImage fitted(QImage image, const QString &file)
    {
        const QSize size = QImageReader(":/" + file).size();
        if ((image.width() > image.height()) && (size.width() < size.height())) {
            image = image.transformed(QTransform().rotate(90));
        }
        const bool socket = file.startsWith("sockets/") && (size.width() == size.height());
        const int margin = socket ? SOCKET_MARGIN : 0;
        QImage fitted(size, QImage::Format_ARGB32_Premultiplied);
        fitted.fill(Qt::transparent);
        const QRect target = fitted.rect().marginsRemoved({margin, margin, margin, margin});
        QPainter(&fitted).drawImage(target.topLeft(),
                                    image.scaled(target.size(),
                                                 Qt::IgnoreAspectRatio,
                                                 Qt::SmoothTransformation));
        return fitted;
    }

} // namespace

GameArtwork::GameArtwork(NetworkManager &network_manager, const QDir &data_dir)
    : m_network_manager(network_manager)
    , m_folder(data_dir.absoluteFilePath("artwork"))
{
    QDir::setSearchPaths("art", {m_folder, ":/"});
}

void GameArtwork::download()
{
    if (!m_running) {
        m_running = true;
        m_task = run();
    }
}

bool GameArtwork::remove()
{
    // Of a link only the link goes, never what is in the folder it names.
    const QFileInfo folder(m_folder);
    const bool removed = (folder.isSymbolicLink() || folder.isJunction())
                             ? (QFile::remove(m_folder) || QDir().rmdir(m_folder))
                             : QDir(m_folder).removeRecursively();
    QPixmapCache::clear();
    return removed;
}

QCoro::Task<> GameArtwork::run()
{
    const auto images = co_await fetchImages();
    const auto installed = images ? install(*images) : std::unexpected(images.error());
    if (installed) {
        spdlog::info("GameArtwork: installed {} images in {}", images->size(), m_folder);
    } else {
        spdlog::warn("GameArtwork: not installed: {}", installed.error());
    }
    m_running = false;
    emit finished(installed ? QString() : installed.error());
}

QCoro::Task<std::expected<GameArtwork::Images, QString>> GameArtwork::fetchImages()
{
    const auto index = co_await fetch(QUrl(INDEX_URL));
    if (!index) {
        co_return std::unexpected(index.error());
    }
    const std::map<QString, Place> places = readIndex(*index);
    std::map<QString, std::vector<std::pair<QString, QRect>>> files_by_sheet;
    for (const auto &[file, name] : gameNames()) {
        const auto place = places.find(name);
        if (place == places.end()) {
            co_return std::unexpected("the game's index has no " + name);
        }
        files_by_sheet[place->second.sheet].emplace_back(file, place->second.rect);
    }

    Images images;
    for (const auto &[sheet_name, files] : files_by_sheet) {
        const auto reply = co_await fetch(QUrl(QString(SHEET_URL).arg(sheet_name)));
        if (!reply) {
            co_return std::unexpected(reply.error());
        }
        const QImage sheet = QImage::fromData(*reply);
        for (const auto &[file, rect] : files) {
            if (rect.isEmpty() || !sheet.rect().contains(rect)) {
                co_return std::unexpected(sheet_name + " does not hold " + file);
            }
            images.emplace(file, fitted(sheet.copy(rect), file));
        }
    }
    co_return images;
}

QCoro::Task<std::expected<QByteArray, QString>> GameArtwork::fetch(QUrl url)
{
    QNetworkRequest request(url);
    request.setTransferTimeout(kArtworkTimeout);
    const std::unique_ptr<QNetworkReply, QScopedPointerDeleteLater> reply(
        m_network_manager.get(request));
    co_await reply.get();
    if (reply->error() != QNetworkReply::NoError) {
        co_return std::unexpected(reply->errorString());
    }
    co_return reply->readAll();
}

std::expected<void, QString> GameArtwork::install(const Images &images)
{
    QTemporaryDir staged(m_folder + "-XXXXXX");
    for (const auto &[file, image] : images) {
        const QString path = staged.filePath(file);
        if (!QDir().mkpath(QFileInfo(path).path()) || !image.save(path)) {
            return std::unexpected("cannot write " + path);
        }
    }
    if (!remove() || !QDir().rename(staged.path(), m_folder)) {
        return std::unexpected("cannot replace " + m_folder);
    }
    return {};
}
