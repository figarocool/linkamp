#ifndef CLOUDPLAYLISTSYNC_H
#define CLOUDPLAYLISTSYNC_H

#include <QObject>
#include <QByteArray>
#include <QHash>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QTcpServer>
#include <QTimer>
#include <QUrl>
#include <functional>

class QNetworkReply;

class CloudPlaylistSync final : public QObject
{
    Q_OBJECT
public:
    enum class Provider { GoogleDrive, OneDrive };
    Q_ENUM(Provider)

    explicit CloudPlaylistSync(QObject *parent = nullptr);
    bool isConnected() const { return m_connected; }
    QString providerName() const;
    void connectProvider(Provider provider);
    void resumeSavedProvider(bool preferRemote = false);
    void disconnectProvider();
    void publish(const QByteArray &playlist);
    void reportPlaylistLoadResult(bool applied, const QString &errorMessage = {});
    // Merge the downloaded cloud playlist with the local one instead of
    // replacing it. Used only when the user explicitly reconnects a provider.
    void setMergeOnNextSync(bool merge) { m_mergePending = merge; }
    bool consumeMergeMode();

signals:
    void playlistDownloaded(const QByteArray &data);
    void statusChanged(const QString &message);
    void errorOccurred(const QString &message);
    // Emitted when the saved session can no longer be refreshed (for example
    // Google returns invalid_grant). The dead credentials are removed so the
    // app stops retrying and the user only needs to reconnect once.
    void reauthenticationRequired(const QString &message);

private:
    struct OAuthAttempt {
        quint64 generation = 0;
        QString state;
        QString codeVerifier;
        QString redirectUri;
    };

    void beginAuthorization();
    void handleBrowserRequest();
    void exchangeCode(const QString &code, const QString &codeVerifier,
                      const QString &redirectUri);
    void refreshAccessToken(std::function<void(bool)> done = {});
    void checkRemote();
    void downloadRemote(const QString &version);
    void uploadRemote();
    void apiRequest(const QByteArray &method, const QUrl &url,
                    const QByteArray &body,
                    std::function<void(int, QByteArray)> done,
                    const QByteArray &contentType = {},
                    bool retryAfterAuthRefresh = true);
    QString clientId() const;
    QString clientSecret() const;
    QString refreshTokenKey() const;
    QString remoteFileKey() const;
    QString remoteVersionKey() const;
    void setProvider(Provider provider);
    void saveProvider(Provider provider);

    QNetworkAccessManager m_network;
    QTcpServer m_callbackServer;
    QTimer m_pollTimer;
    Provider m_provider = Provider::GoogleDrive;
    QByteArray m_playlistData;
    QByteArray m_accessToken;
    QString m_refreshToken;
    QString m_codeVerifier;
    QString m_state;
    QString m_redirectUri;
    QString m_remoteFileId;
    QString m_remoteVersion;
    QString m_pendingRemoteVersion;
    quint64 m_authAttempt = 0;
    QHash<quint16, OAuthAttempt> m_oauthAttemptsByPort;
    bool m_connected = false;
    bool m_uploading = false;
    bool m_polling = false;
    bool m_localDirty = false;
    bool m_mergePending = false;
    bool m_downloadMerge = false;
};

#endif // CLOUDPLAYLISTSYNC_H
