#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QTextEdit>
#include <QListWidget>
#include <QProgressBar>
#include <QLabel>
#include <QPushButton>
#include <QLineEdit>
#include <QSystemTrayIcon>
#include <QMap>
#include <QPair>
#include <QTextBrowser>
#include "NetworkManager.h"
#include "FileServer.h"
#include "FileClient.h"

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

private slots:
    void sendChatMessage();
    void attachFile();
    void shareUrl();
    void sendCodeSnippet();
    void onConversationSelected(QListWidgetItem *current, QListWidgetItem *previous);
    void openReceivedFilesFolder();
    void setUsername();

    // Network slots
    void onUserDiscovered(const QString &username, const QString &ip);
    void onUserRemoved(const QString &ip);
    void onMessageReceived(const QString &sender, const QString &target, const QString &content, const QString &type);
    void onConnectionStatusChanged(const QString &ip, bool connected);
    void onFileTransferRequest(const QString &sender, const QString &fileName, qint64 size);
    void onFileReceived(const QString &fileName);
    void onFileTransferProgress(qint64 sent, qint64 total);
    void onFileTransferComplete();
    void onFileTransferError(const QString &error);
    void onServerStarted(quint16 port);
    void onServerStartFailed(const QString &reason);

private:
    void setupUi();
    void applyStyles();
void appendChatMessage(const QString &sender, const QString &msg, bool isCode = false, bool isSelf = false, bool showSender = true);
    void appendFileAttachment(const QString &fileName, qint64 size, bool isSelf = false);
    void appendUrlAttachment(const QString &url, const QString &description, bool isSelf = false);
    void showTrayNotification(const QString &title, const QString &message);

    // Conversation management
    enum ConversationType { TeamChat, PrivateChat };
    struct Conversation {
        ConversationType type;
        QString name;
        QString targetIp;
    };

    void addConversation(const Conversation &conv);
    void switchToConversation(const QString &identifier);
    void loadChatHistory(const QString &identifier);
    void saveChatMessage(const QString &identifier, const QString &sender, const QString &message);
    void updateUserStatus(const QString &ip, bool online);
    QString getUsernameFromIp(const QString &ip) const;
    void addMessageToConversation(const QString &identifier, const QString &sender, const QString &content, bool isCode = false);

    NetworkManager *netManager;
    FileServer *fileServer;
    FileClient *fileClient;
    QSystemTrayIcon *trayIcon;

    // UI Elements
    QListWidget *conversationList;
    QTextBrowser *chatDisplay;
    QTextEdit *messageInput;
    QProgressBar *progressBar;
    QLabel *statusLabel;
    QLabel *chatTitle;
    QLabel *chatSubtitle;
    QPushButton *sendButton;
    QPushButton *attachButton;
    QPushButton *urlButton;
    QPushButton *codeButton;
    QPushButton *emojiButton;
    QPushButton *openFolderButton;
    QPushButton *setUsernameButton;
    QLineEdit *usernameEdit;
    QLabel *localUserLabel;

    QString myUsername;
    QList<Conversation> conversations;
    Conversation *currentConversation;
    QMap<QString, QList<QPair<QString, QString>>> chatHistory; // identifier -> list of (sender, message)
    QMap<QString, QListWidgetItem*> conversationItems;
    QMap<QString, QString> knownUsers;
    QMap<QString, QString> usernameToIp;
    QMap<QString, bool> userOnlineStatus;
    QMap<QString, int> unreadCounts;
};

#endif // MAINWINDOW_H
