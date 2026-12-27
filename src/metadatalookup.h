/*
 * SPDX-FileCopyrightText: 2026 Sectorfive
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef METADATALOOKUP_H
#define METADATALOOKUP_H

#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;

// Information about the playing media that was found online. It fills in what
// local tags and filenames do not provide: the clean title, release year, IMDb
// rating and genres with a poster for movies and series, or artist, album and
// cover art for music.
struct OnlineMetadata {
    enum class Kind {
        None,
        Movie,
        Series,
        Music,
    };

    Kind kind{Kind::None};
    QString title;
    QString year;
    QString imdbId;
    QString imdbRating;
    QStringList genres;
    QString runtime;
    QString artist;
    QString album;
    QString imageUrl;
    QString pageUrl;
    QString source;

    bool isValid() const
    {
        return kind != Kind::None;
    }
};

// Asks free, key-less public services about the file being played:
//  - IMDb's suggestion API plus Cinemeta for movies and series (title, year,
//    IMDb rating, genres, runtime, poster, IMDb link)
//  - Deezer for music (artist, album, cover art, track link)
//
// Only local files are looked up and only the search text leaves the machine.
// One lookup runs at a time; starting a new one cancels the previous one.
class MetadataLookup : public QObject
{
    Q_OBJECT

public:
    explicit MetadataLookup(QObject *parent = nullptr);
    ~MetadataLookup() override;

    // Title, artist and album are the local tags (may be empty). The filename
    // is used to fill in whatever the tags do not contain.
    void lookup(const QUrl &url,
                bool videoHint,
                const QString &title,
                const QString &artist,
                const QString &album,
                double durationSeconds);
    void cancel();

Q_SIGNALS:
    void finished(const OnlineMetadata &metadata);

private:
    struct Suggestion {
        QString id;
        QString title;
        QString typeLabel;
        QString qid;
        QString year;
        QString imageUrl;
    };

    QNetworkReply *get(const QUrl &url);
    void abortReply();
    void emitResult(const OnlineMetadata &metadata, quint64 serial);

    void startVideoLookup(const QString &queryTitle, const QString &yearHint, bool seriesHint);
    void handleVideoSuggestion(QNetworkReply *reply, quint64 serial, const QString &queryTitle, const QString &yearHint);
    void startCinemeta(const Suggestion &suggestion, const QString &yearHint, quint64 serial);
    void handleCinemeta(QNetworkReply *reply, quint64 serial, const Suggestion &suggestion, const QString &yearHint);
    void finishVideoBasic(const Suggestion &suggestion, const QString &yearHint, quint64 serial);

    void startMusicLookup(const QString &title, const QString &artist, bool fallback);
    void handleMusic(QNetworkReply *reply, quint64 serial, const QString &searchTitle, const QString &searchArtist, bool fallback);

    QNetworkAccessManager *m_network{nullptr};
    QNetworkReply *m_reply{nullptr};
    quint64 m_serial{0};

    QString m_titleHint;
    QString m_artistHint;
    QString m_albumHint;
    double m_durationSeconds{0.0};

    QString m_cacheKey;
    QHash<QString, OnlineMetadata> m_cache;
};

#endif // METADATALOOKUP_H
