// Automated checks for playlist saving/loading and shared helpers.
// Build with -DLINKAMP_BUILD_TESTS=ON and run with ctest.

#include "qmediaplaylist.h"
#include "util.h"

#include <QFile>
#include <QMediaMetaData>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

class PlaylistTest : public QObject
{
    Q_OBJECT

private:
    static bool waitForLoad(QMediaPlaylist &playlist, const QUrl &location, const char *format)
    {
        QSignalSpy loaded(&playlist, &QMediaPlaylist::loaded);
        QSignalSpy failed(&playlist, &QMediaPlaylist::loadFailed);
        playlist.load(location, format);
        QTest::qWaitFor([&] { return !loaded.isEmpty() || !failed.isEmpty(); }, 5000);
        return !loaded.isEmpty();
    }

private slots:
    void saveAndLoadKeepsAccentedTitles()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        const QUrl first = QUrl::fromLocalFile(dir.filePath(QStringLiteral("Città vecchia.mp3")));
        const QUrl second = QUrl::fromLocalFile(dir.filePath(QStringLiteral("Über Ñandú.flac")));

        QMediaMetaData firstMeta;
        firstMeta.insert(QMediaMetaData::Title, QStringLiteral("Perché è così"));
        firstMeta.insert(QMediaMetaData::AlbumArtist, QStringLiteral("Fabrizio De André"));
        firstMeta.insert(QMediaMetaData::Duration, qint64(245000));

        QMediaPlaylist saved;
        saved.addMedia(first, firstMeta);
        saved.addMedia(second);

        const QUrl location = QUrl::fromLocalFile(dir.filePath(QStringLiteral("playlist.m3u8")));
        QVERIFY(saved.save(location, "m3u8"));

        // Load and save twice: accents must not turn into mojibake.
        for (int round = 0; round < 2; ++round) {
            QMediaPlaylist loaded;
            QVERIFY(waitForLoad(loaded, location, "m3u8"));
            QCOMPARE(loaded.mediaCount(), 2);
            QCOMPARE(loaded.media(0), first);
            QCOMPARE(loaded.media(1), second);

            const QMediaMetaData meta = loaded.mediaMetadata(0);
            QCOMPARE(meta.value(QMediaMetaData::Title).toString(), QStringLiteral("Perché è così"));
            QCOMPARE(meta.value(QMediaMetaData::Author).toString(), QStringLiteral("Fabrizio De André"));
            QCOMPARE(meta.value(QMediaMetaData::Duration).toLongLong(), qint64(245000));

            QVERIFY(loaded.save(location, "m3u8"));
        }

        QFile file(location.toLocalFile());
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray bytes = file.readAll();
        QVERIFY(bytes.startsWith("#EXTM3U"));
        QVERIFY(bytes.contains(QStringLiteral("Perché è così").toUtf8()));
        QVERIFY(!bytes.contains("Ã"));
    }

    void loadsUtf8PlaylistWithExtm3uHeader()
    {
        // Regression: the #EXTM3U header used to win over the explicit
        // format, so UTF-8 playlists were decoded as Latin-1.
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("list.m3u8"));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("#EXTM3U\n#EXTINF:61,Caetano Veloso - Coração vagabundo\n");
        file.write(QStringLiteral("%1\n").arg(dir.filePath(QStringLiteral("coração.mp3"))).toUtf8());
        file.close();

        QMediaPlaylist playlist;
        QVERIFY(waitForLoad(playlist, QUrl::fromLocalFile(path), "m3u8"));
        QCOMPARE(playlist.mediaCount(), 1);
        QCOMPARE(playlist.media(0).toLocalFile(), dir.filePath(QStringLiteral("coração.mp3")));
        QCOMPARE(playlist.mediaMetadata(0).value(QMediaMetaData::Title).toString(),
                 QStringLiteral("Coração vagabundo"));
    }

    void youtubeUrls_data()
    {
        QTest::addColumn<QString>("url");
        QTest::addColumn<QString>("id");
        QTest::newRow("watch") << "https://www.youtube.com/watch?v=dQw4w9WgXcQ&t=10" << "dQw4w9WgXcQ";
        QTest::newRow("short link") << "https://youtu.be/dQw4w9WgXcQ" << "dQw4w9WgXcQ";
        QTest::newRow("shorts") << "https://youtube.com/shorts/abcDEF12345" << "abcDEF12345";
        QTest::newRow("embed nocookie") << "https://www.youtube-nocookie.com/embed/abcDEF12345" << "abcDEF12345";
        QTest::newRow("music") << "https://music.youtube.com/watch?v=abcDEF12345" << "abcDEF12345";
        QTest::newRow("not youtube") << "https://example.com/watch?v=abcDEF12345" << "";
        QTest::newRow("look-alike host") << "https://notyoutube.com/watch?v=abcDEF12345" << "";
        QTest::newRow("local file") << "file:///music/youtube.com.mp3" << "";
    }

    void youtubeUrls()
    {
        QFETCH(QString, url);
        QFETCH(QString, id);
        QCOMPARE(isYouTubeUrl(QUrl(url)), !id.isEmpty());
        QCOMPARE(youtubeVideoId(QUrl(url)), id);
    }

    void formatDurations()
    {
        QCOMPARE(formatDuration(0), QStringLiteral("00:00"));
        QCOMPARE(formatDuration(61000), QStringLiteral("01:01"));
        QCOMPARE(formatDuration(3599000), QStringLiteral("59:59"));
        QCOMPARE(formatDuration(3723000), QStringLiteral("01:02:03"));
    }

    void repairsMojibake()
    {
        const QString original = QStringLiteral("Perché è così");
        const QString once = QString::fromLatin1(original.toUtf8());
        const QString twice = QString::fromLatin1(once.toUtf8());
        QCOMPARE(repairUtf8Mojibake(once), original);
        QCOMPARE(repairUtf8Mojibake(twice), original);
        QCOMPARE(repairUtf8Mojibake(original), original);
        QCOMPARE(repairUtf8Mojibake(QStringLiteral("plain ascii")), QStringLiteral("plain ascii"));
    }

    void audioFiles()
    {
        QVERIFY(isAudioFile(QStringLiteral("/music/Song.MP3")));
        QVERIFY(isAudioFile(QStringLiteral("track.flac")));
        QVERIFY(!isAudioFile(QStringLiteral("cover.jpg")));
        QVERIFY(!isAudioFile(QStringLiteral("notes.txt")));
    }
};

QTEST_GUILESS_MAIN(PlaylistTest)
#include "tst_playlist.moc"
