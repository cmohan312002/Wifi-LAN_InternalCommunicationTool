#pragma once
#include <QMainWindow>
#include <QListWidget>
#include <QTextEdit>
#include <QLabel>
#include <QPushButton>
#include <QProgressBar>
#include <QSystemTrayIcon>
#include <QMap>
#include <QKeyEvent>

#include "NetworkManager.h"
#include "FileServer.h"
#include "FileClient.h"

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

protected:
    bool eventFilter(QObject *obj, QEvent *event) override;

private slots:
    // UI actions
    void sendChatMessage();
    void attachFile();
    void shareUrl();
    void sendCodeSnippet();
    void openReceivedFilesFolder();
    void changeUsername();

    // NetworkManager signals
    void onUserJoined(const QString &username, const QString &ip);
    void onUserLeft(const QString &ip);
    void onPeerConnected(const QString &ip);
    void onPeerDisconnected(const QString &ip);
    void onMessageReceived(const QString &sender, const QString &content,
                           const QString &type);

    // FileServer signals
    void onFileTransferStarted(const QString &sender, const QString &senderIp,
                               const QString &fileName, qint64 size);
    void onFileReceived(const QString &sender, const QString &senderIp,
                        const QString &fileName);
    void onFileTransferProgress(qint64 received, qint64 total);
    void onServerStarted(quint16 port);
    void onServerStartFailed(const QString &reason);

    // FileClient signals
    void onTransferProgress(qint64 sent, qint64 total);
    void onTransferComplete();
    void onTransferError(const QString &error);

private:
    void setupUi();
    void applyStyles();
    void appendChatMessage(const QString &sender, const QString &msg,
                           bool isCode, bool isSelf);
    void appendFileCard(const QString &fileName, qint64 size, bool isSelf);
    void appendUrlCard(const QString &url, bool isSelf);
    void scrollToBottom();
    void updateMemberCount();
    void showTray(const QString &title, const QString &msg);
    void refreshMemberList();

    NetworkManager  *netManager;
    FileServer      *fileServer;
    FileClient      *fileClient;
    QSystemTrayIcon *trayIcon;
    QString          myUsername;

    // ip -> username for all known online members
    QMap<QString, QString> members;
    // ip -> true if TCP is also connected (ready to send)
    QMap<QString, bool>    tcpReady;

    // Widgets
    QListWidget  *memberList;
    QTextEdit    *chatDisplay;
    QTextEdit    *messageInput;
    QPushButton  *sendButton;
    QPushButton  *attachButton;
    QPushButton  *urlButton;
    QPushButton  *codeButton;
    QPushButton  *openFolderButton;
    QLabel       *chatTitle;
    QLabel       *memberCountLabel;
    QLabel       *statusLabel;
    QProgressBar *progressBar;
};
