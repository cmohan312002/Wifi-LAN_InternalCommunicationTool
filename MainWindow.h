#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QTextEdit>
#include <QListWidget>
#include <QTreeView>
#include <QFileSystemModel>
#include <QProgressBar>
#include <QLabel>
#include <QPushButton>
#include <QLineEdit>
#include <QSystemTrayIcon>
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
    void sendPrivateMessage();
    void sendCodeSnippet();
    void sendFileToUser();
    void sendFolderToUser();
    void onFileBrowserDoubleClicked(const QModelIndex &index);
    void onUserListItemDoubleClicked(QListWidgetItem *item);
    void openReceivedFilesFolder();
    void setUsername();

    // Network slots
    void onUserDiscovered(const QString &username, const QString &ip);
    void onUserRemoved(const QString &ip);
    void onMessageReceived(const QString &sender, const QString &content, const QString &type);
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
    void appendChatMessage(const QString &sender, const QString &msg, bool isCode = false);
    QString getSelectedUserIp() const;
    void showTrayNotification(const QString &title, const QString &message);
    void updateUserListStatus(const QString &ip, bool online);

    NetworkManager *netManager;
    FileServer *fileServer;
    FileClient *fileClient;
    QSystemTrayIcon *trayIcon;

    // UI Elements
    QListWidget *userList;
    QTextEdit *chatDisplay;
    QTextEdit *messageInput;
    QTreeView *fileBrowser;
    QFileSystemModel *fileModel;
    QProgressBar *progressBar;
    QLabel *statusLabel;
    QPushButton *sendToAllButton;
    QPushButton *sendPrivateButton;
    QPushButton *sendCodeButton;
    QPushButton *sendFileButton;
    QPushButton *sendFolderButton;
    QPushButton *openFolderButton;
    QPushButton *setUsernameButton;
    QLineEdit *usernameEdit;
    QLabel *localUserLabel;

    QString myUsername;
    QMap<QString, QListWidgetItem*> userItems;
};

#endif // MAINWINDOW_H
