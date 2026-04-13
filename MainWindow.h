#pragma once

#include <QMainWindow>
#include <QListWidget>
#include <QTextEdit>        // changed from QTextBrowser
#include <QPushButton>
#include <QLabel>
#include <QProgressBar>
#include <QSystemTrayIcon>
#include <QMap>
#include <QList>

#include "NetworkManager.h"
#include "FileServer.h"
#include "FileClient.h"

enum ConversationType { TeamChat, PrivateChat };

struct Conversation {
    ConversationType type;
    QString          name;
    QString          targetIp;
};

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

private slots:
    // UI
    void sendChatMessage();
    void attachFile();
    void shareUrl();
    void sendCodeSnippet();
    void openReceivedFilesFolder();
    void setUsername();
    void onConversationSelected(QListWidgetItem *current, QListWidgetItem *previous);

    // Network
    void onUserDiscovered(const QString &username, const QString &ip);
    void onUserRemoved(const QString &ip);
    void onMessageReceived(const QString &sender, const QString &routingId,
                           const QString &content, const QString &type);
    void onConnectionStatusChanged(const QString &ip, bool connected);

    // File transfer — updated signatures carrying sender info
    void onFileTransferStarted(const QString &senderName, const QString &senderIp,
                               const QString &fileName, qint64 size);
    void onFileReceived(const QString &senderName, const QString &senderIp,
                        const QString &fileName);
    void onFileTransferProgress(qint64 sent, qint64 total);
    void onFileTransferComplete();
    void onFileTransferError(const QString &error);
    void onServerStarted(quint16 port);
    void onServerStartFailed(const QString &reason);

private:
    void setupUi();
    void applyStyles();

    // Conversation helpers
    void addConversation(const Conversation &conv);
    void switchToConversation(const QString &identifier);
    void loadChatHistory(const QString &identifier);
    void saveChatMessage(const QString &identifier, const QString &sender, const QString &message);
    void updateUserStatus(const QString &ip, bool online);
    void addMessageToConversation(const QString &identifier, const QString &sender,
                                  const QString &content, bool isCode);

    // Display helpers
    void appendChatMessage(const QString &sender, const QString &msg,
                           bool isCode, bool isSelf, bool showSender);
    void appendFileAttachment(const QString &fileName, qint64 size, bool isSelf);
    void appendUrlAttachment(const QString &url, const QString &description, bool isSelf);
    void scrollToBottom();
    void showTrayNotification(const QString &title, const QString &message);

    // ---- Managers ----
    NetworkManager    *netManager;
    FileServer        *fileServer;
    FileClient        *fileClient;
    QSystemTrayIcon   *trayIcon;

    // ---- UI widgets ----
    QListWidget  *conversationList;
    QTextEdit    *chatDisplay;          // QTextEdit read-only (not QTextBrowser)
    QTextEdit    *messageInput;
    QPushButton  *sendButton;
    QPushButton  *attachButton;
    QPushButton  *urlButton;
    QPushButton  *codeButton;
    QPushButton  *openFolderButton;
    QPushButton  *setUsernameButton;
    QLabel       *chatTitle;
    QLabel       *chatSubtitle;
    QLabel       *localUserLabel;
    QLabel       *statusLabel;
    QProgressBar *progressBar;

    // ---- State ----
    QString myUsername;
    Conversation *currentConversation;

    QList<Conversation>              conversations;
    QMap<QString, QListWidgetItem*>  conversationItems;   // identifier → item
    QMap<QString, QList<QPair<QString,QString>>> chatHistory;  // identifier → [(sender,msg)]
    QMap<QString, int>               unreadCounts;
    QMap<QString, QString>           knownUsers;          // ip → username
    QMap<QString, QString>           usernameToIp;        // username → ip
    QMap<QString, bool>              userOnlineStatus;    // ip → online
};
