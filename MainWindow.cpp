#include "MainWindow.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QSplitter>
#include <QInputDialog>
#include <QFileDialog>
#include <QMessageBox>
#include <QMenuBar>
#include <QToolBar>
#include <QStatusBar>
#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QDesktopServices>
#include <QStandardPaths>
#include <QUrl>
#include <QDataStream>
#include <QDebug>
#include <QSettings>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , netManager(new NetworkManager(this))
    , fileServer(new FileServer(this))
    , fileClient(new FileClient(this))
    , trayIcon(new QSystemTrayIcon(this))

{
    // ---------- Load saved username or create new one ----------
    QSettings settings("MarknStamp", "Share");
    myUsername = settings.value("username", QString()).toString();
    if (myUsername.isEmpty()) {
        myUsername = QString("User_%1").arg(QDateTime::currentMSecsSinceEpoch() % 10000);
        settings.setValue("username", myUsername);
    }
    setupUi();
    setWindowTitle("MarknStamp Share");
    setMinimumSize(1000, 700);

    usernameEdit->setText(myUsername);
     localUserLabel->setText(QString("You: %1").arg(myUsername));
    fileClient->setUsername(myUsername);

    trayIcon->setIcon(QIcon()); // optional
    trayIcon->show();

    // Connect UI signals
    connect(sendToAllButton, &QPushButton::clicked, this, &MainWindow::sendChatMessage);
    connect(sendPrivateButton, &QPushButton::clicked, this, &MainWindow::sendPrivateMessage);
    connect(sendCodeButton, &QPushButton::clicked, this, &MainWindow::sendCodeSnippet);
    connect(sendFileButton, &QPushButton::clicked, this, &MainWindow::sendFileToUser);
    connect(sendFolderButton, &QPushButton::clicked, this, &MainWindow::sendFolderToUser);
    connect(openFolderButton, &QPushButton::clicked, this, &MainWindow::openReceivedFilesFolder);
    connect(setUsernameButton, &QPushButton::clicked, this, &MainWindow::setUsername);
    connect(userList, &QListWidget::itemDoubleClicked, this, &MainWindow::onUserListItemDoubleClicked);
    connect(fileBrowser, &QTreeView::doubleClicked, this, &MainWindow::onFileBrowserDoubleClicked);

    // Connect NetworkManager signals
    connect(netManager, &NetworkManager::userDiscovered, this, &MainWindow::onUserDiscovered);
    connect(netManager, &NetworkManager::userRemoved, this, &MainWindow::onUserRemoved);
    connect(netManager, &NetworkManager::messageReceived, this, &MainWindow::onMessageReceived);
    connect(netManager, &NetworkManager::connectionStatusChanged, this, &MainWindow::onConnectionStatusChanged);
    connect(netManager, &NetworkManager::fileTransferRequest, this, &MainWindow::onFileTransferRequest);

    // Connect FileServer signals
    connect(fileServer, &FileServer::fileReceived, this, &MainWindow::onFileReceived);
    connect(fileServer, &FileServer::serverStarted, this, &MainWindow::onServerStarted);
    connect(fileServer, &FileServer::serverStartFailed, this, &MainWindow::onServerStartFailed);
    connect(fileServer, &FileServer::receiveProgress, this, &MainWindow::onFileTransferProgress);

    // Connect FileClient signals
    connect(fileClient, &FileClient::transferProgress, this, &MainWindow::onFileTransferProgress);
    connect(fileClient, &FileClient::transferComplete, this, &MainWindow::onFileTransferComplete);
    connect(fileClient, &FileClient::errorOccurred, this, &MainWindow::onFileTransferError);

    // Start services
    netManager->setUsername(myUsername);
    netManager->startDiscovery();
    fileServer->startServer(17117, 5);

    // File system model
    fileModel = new QFileSystemModel(this);
    fileModel->setRootPath(QDir::homePath());
    fileModel->setFilter(QDir::AllEntries | QDir::NoDotAndDotDot);
    fileBrowser->setModel(fileModel);
    fileBrowser->setRootIndex(fileModel->index(QDir::homePath()));
    fileBrowser->setSortingEnabled(true);
    fileBrowser->setAnimated(true);
    fileBrowser->setColumnWidth(0, 250);
}

MainWindow::~MainWindow()
{
    trayIcon->hide();
}

void MainWindow::setupUi()
{
    QWidget *central = new QWidget(this);
    setCentralWidget(central);
    QVBoxLayout *mainLayout = new QVBoxLayout(central);

    // Menu bar
    QMenuBar *menuBar = this->menuBar();
    QMenu *fileMenu = menuBar->addMenu("&File");
    QAction *exitAction = fileMenu->addAction("E&xit");
    connect(exitAction, &QAction::triggered, this, &QMainWindow::close);
    QMenu *helpMenu = menuBar->addMenu("&Help");
    helpMenu->addAction("About", []() {
        QMessageBox::about(nullptr, "MarknStamp Share",
                           "Professional LAN file sharing for MarknStamp team.\n"
                           "Share messages, code, files and folders seamlessly.");
    });

    // Toolbar
    QToolBar *toolBar = addToolBar("Main");
    toolBar->setMovable(false);
    usernameEdit = new QLineEdit(this);
    usernameEdit->setPlaceholderText("Your name");
    usernameEdit->setText(myUsername);
    usernameEdit->setMaximumWidth(150);
    setUsernameButton = new QPushButton("Set Name");
    toolBar->addWidget(new QLabel("   Name: "));
    toolBar->addWidget(usernameEdit);
    toolBar->addWidget(setUsernameButton);
    toolBar->addSeparator();
    openFolderButton = new QPushButton("📂 Received Files");
    toolBar->addWidget(openFolderButton);

    // Main splitter
    QSplitter *mainSplitter = new QSplitter(Qt::Horizontal);

    // Left panel: Users
    QWidget *leftPanel = new QWidget();
    QVBoxLayout *leftLayout = new QVBoxLayout(leftPanel);
    leftLayout->addWidget(new QLabel("<b>Colleagues Online</b>"));
    userList = new QListWidget();
    leftLayout->addWidget(userList);
    localUserLabel = new QLabel(QString("You: %1").arg(myUsername));
    localUserLabel->setStyleSheet("color: #666; padding: 5px;");
    leftLayout->addWidget(localUserLabel);

    // Center panel: Chat
    QWidget *centerPanel = new QWidget();
    QVBoxLayout *centerLayout = new QVBoxLayout(centerPanel);
    centerLayout->addWidget(new QLabel("<b>Team Chat</b>"));
    chatDisplay = new QTextEdit();
    chatDisplay->setReadOnly(true);
    centerLayout->addWidget(chatDisplay, 3);

    messageInput = new QTextEdit();
    messageInput->setPlaceholderText("Type a message or paste code...");
    messageInput->setMaximumHeight(80);
    centerLayout->addWidget(messageInput);

    QHBoxLayout *buttonRow = new QHBoxLayout();
    sendToAllButton = new QPushButton("Send to All");
    sendPrivateButton = new QPushButton("Send Private");
    sendCodeButton = new QPushButton("Send as Code");
    sendFileButton = new QPushButton("Send File...");
    sendFolderButton = new QPushButton("Send Folder...");
    buttonRow->addWidget(sendToAllButton);
    buttonRow->addWidget(sendPrivateButton);
    buttonRow->addWidget(sendCodeButton);
    buttonRow->addWidget(sendFileButton);
    buttonRow->addWidget(sendFolderButton);
    centerLayout->addLayout(buttonRow);

    // Right panel: File Browser
    QWidget *rightPanel = new QWidget();
    QVBoxLayout *rightLayout = new QVBoxLayout(rightPanel);
    rightLayout->addWidget(new QLabel("<b>Your Files</b>"));
    fileBrowser = new QTreeView();
    rightLayout->addWidget(fileBrowser);
    QPushButton *sendFromBrowserBtn = new QPushButton("Send Selected Item");
    connect(sendFromBrowserBtn, &QPushButton::clicked, this, &MainWindow::sendFileToUser);
    rightLayout->addWidget(sendFromBrowserBtn);

    mainSplitter->addWidget(leftPanel);
    mainSplitter->addWidget(centerPanel);
    mainSplitter->addWidget(rightPanel);
    mainSplitter->setSizes({200, 500, 250});
    mainLayout->addWidget(mainSplitter);

    // Status bar
    statusBar()->showMessage("Ready");
    progressBar = new QProgressBar();
    progressBar->setVisible(false);
    progressBar->setMaximumWidth(200);
    statusLabel = new QLabel("Not connected");
    statusBar()->addPermanentWidget(statusLabel);
    statusBar()->addPermanentWidget(progressBar);
}

// ---------- UI Slots ----------

void MainWindow::sendChatMessage()
{
    QString msg = messageInput->toPlainText().trimmed();
    if (msg.isEmpty()) return;
    netManager->sendMessageToAll(msg, "MSG");
    appendChatMessage("You", msg);
    messageInput->clear();
}

void MainWindow::sendPrivateMessage()
{
    QString ip = getSelectedUserIp();
    if (ip.isEmpty()) {
        QMessageBox::information(this, "Select User", "Please select a colleague from the list.");
        return;
    }

    QString msg = messageInput->toPlainText().trimmed();
    if (msg.isEmpty()) return;

    QByteArray data;
    QDataStream stream(&data, QIODevice::WriteOnly);
    stream << QString("MSG") << myUsername << msg;
    netManager->sendDataToUser(ip, data);
    appendChatMessage("You (private)", msg);
    messageInput->clear();
}

void MainWindow::sendCodeSnippet()
{
    QString code = messageInput->toPlainText().trimmed();
    if (code.isEmpty()) return;
    netManager->sendMessageToAll(code, "CODE");
    appendChatMessage("You (code)", code, true);
    messageInput->clear();
}

void MainWindow::sendFileToUser()
{
    QStringList users = netManager->getOnlineUsers();
    if (users.isEmpty()) {
        QMessageBox::information(this, "No Colleagues", "No one else is online.");
        return;
    }

    bool ok;
    QString selected = QInputDialog::getItem(this, "Send File To", "Choose recipient:",
                                             users, 0, false, &ok);
    if (!ok || selected.isEmpty()) return;

    QString ip = selected.section('(', -1).section(')', 0, 0);

    QStringList filePaths;
    QModelIndex idx = fileBrowser->currentIndex();
    if (idx.isValid()) {
        QString path = fileModel->filePath(idx);
        if (QFileInfo(path).isFile())
            filePaths << path;
    }
    if (filePaths.isEmpty())
        filePaths = QFileDialog::getOpenFileNames(this, "Select Files to Send");

    for (const QString &path : filePaths) {
        fileClient->sendFile(ip, path);
        statusBar()->showMessage(QString("Sending %1 to %2").arg(QFileInfo(path).fileName(), selected), 3000);
    }
}

void MainWindow::sendFolderToUser()
{
    QStringList users = netManager->getOnlineUsers();
    if (users.isEmpty()) {
        QMessageBox::information(this, "No Colleagues", "No one else is online.");
        return;
    }

    bool ok;
    QString selected = QInputDialog::getItem(this, "Send Folder To", "Choose recipient:",
                                             users, 0, false, &ok);
    if (!ok || selected.isEmpty()) return;

    QString ip = selected.section('(', -1).section(')', 0, 0);
    QString folderPath = QFileDialog::getExistingDirectory(this, "Select Folder to Send");
    if (folderPath.isEmpty()) return;

    // In production, zip folder first
    QMessageBox::information(this, "Folder Send", "Sending folders not yet implemented. Please zip first.");
    // fileClient->sendFolder(ip, folderPath);
}

void MainWindow::onFileBrowserDoubleClicked(const QModelIndex &index)
{
    QString path = fileModel->filePath(index);
    QFileInfo info(path);
    if (info.isDir())
        fileBrowser->setRootIndex(index);
    else
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

void MainWindow::onUserListItemDoubleClicked(QListWidgetItem *item)
{
    QString ip = item->data(Qt::UserRole).toString();
    QStringList files = QFileDialog::getOpenFileNames(this, "Select Files to Send");
    for (const QString &path : files)
        fileClient->sendFile(ip, path);
}

void MainWindow::openReceivedFilesFolder()
{
    QString path = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
                   + "/MarknStamp_Share";
    QDir().mkpath(path);
    QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

void MainWindow::setUsername()
{
    QString newName = usernameEdit->text().trimmed();
    if (!newName.isEmpty()) {
        myUsername = newName;

        // Save to persistent storage
        QSettings settings("MarknStamp", "Share");
        settings.setValue("username", myUsername);

        netManager->setUsername(myUsername);
        fileClient->setUsername(myUsername);
        localUserLabel->setText(QString("You: %1").arg(myUsername));
        usernameEdit->setText(myUsername);
        statusBar()->showMessage("Username updated and saved", 2000);
    }
}

// ---------- Network Slots ----------

void MainWindow::onUserDiscovered(const QString &username, const QString &ip)
{
    if (userItems.contains(ip)) {
        userItems[ip]->setText(QString("%1 (%2)").arg(username, ip));
    } else {
        QListWidgetItem *item = new QListWidgetItem(QString("%1 (%2)").arg(username, ip));
        item->setData(Qt::UserRole, ip);
        userList->addItem(item);
        userItems[ip] = item;
    }
    updateUserListStatus(ip, true);
}

void MainWindow::onUserRemoved(const QString &ip)
{
    if (userItems.contains(ip)) {
        delete userItems.take(ip);
    }
    updateUserListStatus(ip, false);
}

void MainWindow::onMessageReceived(const QString &sender, const QString &content, const QString &type)
{
    bool isCode = (type == "CODE");
    appendChatMessage(sender, content, isCode);
}

void MainWindow::onConnectionStatusChanged(const QString &ip, bool connected)
{
    updateUserListStatus(ip, connected);
    if (connected)
        statusLabel->setText(QString("Connected to %1").arg(ip));
    else
        statusLabel->setText("Not connected");
}

void MainWindow::onFileTransferRequest(const QString &sender, const QString &fileName, qint64 size)
{
    Q_UNUSED(sender)
    Q_UNUSED(size)
    appendChatMessage("System", QString("Incoming file: %1").arg(fileName));
}

void MainWindow::onFileReceived(const QString &fileName)
{
    if (!fileName.startsWith("Completed:")) {
        showTrayNotification("File Received", QString("%1 saved.").arg(fileName));
    }
    appendChatMessage("System", QString("📁 %1").arg(fileName));
    progressBar->setVisible(false);
}

void MainWindow::onFileTransferProgress(qint64 sent, qint64 total)
{
    progressBar->setVisible(true);
    progressBar->setMaximum(static_cast<int>(total));
    progressBar->setValue(static_cast<int>(sent));
}

void MainWindow::onFileTransferComplete()
{
    progressBar->setVisible(false);
    statusBar()->showMessage("Transfer complete", 2000);
}

void MainWindow::onFileTransferError(const QString &error)
{
    progressBar->setVisible(false);
    QMessageBox::warning(this, "Transfer Error", error);
}

void MainWindow::onServerStarted(quint16 port)
{
    statusBar()->showMessage(QString("File server ready on port %1").arg(port), 3000);
}

void MainWindow::onServerStartFailed(const QString &reason)
{
    QMessageBox::critical(this, "File Server Error",
                          QString("Failed to start file server:\n%1\n\n"
                                  "File receiving will not work.").arg(reason));
}

// ---------- Helper Methods ----------

void MainWindow::appendChatMessage(const QString &sender, const QString &msg, bool isCode)
{
    QString time = QDateTime::currentDateTime().toString("hh:mm:ss");
    QString html;
    if (isCode) {
        html = QString("<b>[%1] %2 (Code):</b><br><pre style='background:#f5f5f5; padding:6px; border-radius:4px;'>%3</pre>")
               .arg(time, sender.toHtmlEscaped(), msg.toHtmlEscaped());
    } else {
        html = QString("<b>[%1] %2:</b> %3<br>")
               .arg(time, sender.toHtmlEscaped(), msg.toHtmlEscaped());
    }
    chatDisplay->append(html);
}

QString MainWindow::getSelectedUserIp() const
{
    QListWidgetItem *item = userList->currentItem();
    return item ? item->data(Qt::UserRole).toString() : QString();
}

void MainWindow::updateUserListStatus(const QString &ip, bool online)
{
    if (userItems.contains(ip)) {
        QListWidgetItem *item = userItems[ip];
        QFont font = item->font();
        font.setBold(online);
        item->setFont(font);
        if (online)
            item->setForeground(Qt::darkGreen);
        else
            item->setForeground(Qt::gray);
    }
}

void MainWindow::showTrayNotification(const QString &title, const QString &message)
{
    trayIcon->showMessage(title, message, QSystemTrayIcon::Information, 3000);
}
