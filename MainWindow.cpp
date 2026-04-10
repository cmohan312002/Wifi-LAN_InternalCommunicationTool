#include "MainWindow.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFileDialog>
#include <QMessageBox>
#include <QMenuBar>
#include <QStatusBar>
#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QDesktopServices>
#include <QStandardPaths>
#include <QUrl>
#include <QDataStream>
#include <QSettings>
#include <QScrollBar>
#include <QInputDialog>
#include <QClipboard>
#include <QPainter>
#include <QPixmap>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , netManager(new NetworkManager(this))
    , fileServer(new FileServer(this))
    , fileClient(new FileClient(this))
    , trayIcon(new QSystemTrayIcon(this))
    , currentConversation(nullptr)
{
    QSettings settings("MarknStamp", "Share");
    myUsername = settings.value("username", QString()).toString();
    if (myUsername.isEmpty()) {
        myUsername = QString("User_%1").arg(QDateTime::currentMSecsSinceEpoch() % 10000);
        settings.setValue("username", myUsername);
    }

    setupUi();
    applyStyles();
    setWindowTitle("MarknStamp Share");
    setMinimumSize(900, 600);

    fileClient->setUsername(myUsername);

    // Tray icon
    QPixmap pixmap(64, 64);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setBrush(QColor("#0078d4"));
    painter.setPen(Qt::NoPen);
    painter.drawEllipse(0, 0, 64, 64);
    painter.setPen(Qt::white);
    painter.setFont(QFont("Segoe UI", 28, QFont::Bold));
    painter.drawText(pixmap.rect(), Qt::AlignCenter, myUsername.left(2).toUpper());
    trayIcon->setIcon(QIcon(pixmap));
    trayIcon->show();

    // Add Team Chat
    Conversation teamConv;
    teamConv.type = TeamChat;
    teamConv.name = "Team Chat";
    teamConv.targetIp = "";
    addConversation(teamConv);
    switchToConversation("team");

    // Connect UI signals
    connect(sendButton, &QPushButton::clicked, this, &MainWindow::sendChatMessage);
    connect(attachButton, &QPushButton::clicked, this, &MainWindow::attachFile);
    connect(urlButton, &QPushButton::clicked, this, &MainWindow::shareUrl);
    connect(codeButton, &QPushButton::clicked, this, &MainWindow::sendCodeSnippet);
    connect(openFolderButton, &QPushButton::clicked, this, &MainWindow::openReceivedFilesFolder);
    connect(setUsernameButton, &QPushButton::clicked, this, &MainWindow::setUsername);
    connect(conversationList, &QListWidget::currentItemChanged, this, &MainWindow::onConversationSelected);

    // Network signals
    connect(netManager, &NetworkManager::userDiscovered, this, &MainWindow::onUserDiscovered);
    connect(netManager, &NetworkManager::userRemoved, this, &MainWindow::onUserRemoved);
    connect(netManager, &NetworkManager::messageReceived, this, &MainWindow::onMessageReceived);
    connect(netManager, &NetworkManager::connectionStatusChanged, this, &MainWindow::onConnectionStatusChanged);
    connect(netManager, &NetworkManager::fileTransferRequest, this, &MainWindow::onFileTransferRequest);

    // FileServer signals
    connect(fileServer, &FileServer::fileReceived, this, &MainWindow::onFileReceived);
    connect(fileServer, &FileServer::serverStarted, this, &MainWindow::onServerStarted);
    connect(fileServer, &FileServer::serverStartFailed, this, &MainWindow::onServerStartFailed);
    connect(fileServer, &FileServer::receiveProgress, this, &MainWindow::onFileTransferProgress);

    // FileClient signals
    connect(fileClient, &FileClient::transferProgress, this, &MainWindow::onFileTransferProgress);
    connect(fileClient, &FileClient::transferComplete, this, &MainWindow::onFileTransferComplete);
    connect(fileClient, &FileClient::errorOccurred, this, &MainWindow::onFileTransferError);

    // Start services
    netManager->setUsername(myUsername);
    netManager->startDiscovery();
    fileServer->startServer(17117, 5);
}

MainWindow::~MainWindow() { trayIcon->hide(); }

void MainWindow::setupUi()
{
    QWidget *central = new QWidget(this);
    setCentralWidget(central);
    QHBoxLayout *mainLayout = new QHBoxLayout(central);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    // Sidebar
    QWidget *sidebar = new QWidget();
    sidebar->setFixedWidth(260);
    sidebar->setObjectName("sidebar");
    QVBoxLayout *sidebarLayout = new QVBoxLayout(sidebar);
    sidebarLayout->setContentsMargins(12, 16, 12, 12);
    sidebarLayout->setSpacing(8);

    QLabel *appName = new QLabel("MarknStamp Share");
    appName->setObjectName("appName");
    sidebarLayout->addWidget(appName);

    // User chip
    QWidget *userChip = new QWidget();
    userChip->setObjectName("userChip");
    QHBoxLayout *chipLayout = new QHBoxLayout(userChip);
    chipLayout->setContentsMargins(10, 8, 10, 8);
    QLabel *avatar = new QLabel(myUsername.left(2).toUpper());
    avatar->setObjectName("userAvatar");
    chipLayout->addWidget(avatar);
    QLabel *userName = new QLabel(myUsername);
    userName->setObjectName("userName");
    chipLayout->addWidget(userName);
    chipLayout->addStretch();
    QLabel *statusDot = new QLabel();
    statusDot->setObjectName("statusDot");
    chipLayout->addWidget(statusDot);
    sidebarLayout->addWidget(userChip);

    QLabel *channelsLabel = new QLabel("CHANNELS");
    channelsLabel->setObjectName("sectionLabel");
    sidebarLayout->addWidget(channelsLabel);

    conversationList = new QListWidget();
    conversationList->setObjectName("conversationList");
    conversationList->setFrameShape(QFrame::NoFrame);
    conversationList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    conversationList->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    conversationList->setUniformItemSizes(true);
    sidebarLayout->addWidget(conversationList, 1);

    QLabel *directLabel = new QLabel("DIRECT MESSAGES");
    directLabel->setObjectName("sectionLabel");
    sidebarLayout->addWidget(directLabel);

    localUserLabel = new QLabel(QString("You: %1").arg(myUsername));
    localUserLabel->setObjectName("localUserLabel");
    sidebarLayout->addWidget(localUserLabel);

    mainLayout->addWidget(sidebar);

    // Main chat area
    QWidget *chatArea = new QWidget();
    chatArea->setObjectName("chatArea");
    QVBoxLayout *chatLayout = new QVBoxLayout(chatArea);
    chatLayout->setContentsMargins(0, 0, 0, 0);
    chatLayout->setSpacing(0);

    // Chat header
    QWidget *chatHeader = new QWidget();
    chatHeader->setObjectName("chatHeader");
    chatHeader->setFixedHeight(60);
    QHBoxLayout *headerLayout = new QHBoxLayout(chatHeader);
    headerLayout->setContentsMargins(20, 0, 20, 0);

    QLabel *headerAvatar = new QLabel("T");
    headerAvatar->setObjectName("headerAvatar");
    headerLayout->addWidget(headerAvatar);

    QVBoxLayout *headerInfo = new QVBoxLayout();
    headerInfo->setSpacing(2);
    chatTitle = new QLabel("Team Chat");
    chatTitle->setObjectName("chatTitle");
    chatSubtitle = new QLabel("0 members online");
    chatSubtitle->setObjectName("chatSubtitle");
    headerInfo->addWidget(chatTitle);
    headerInfo->addWidget(chatSubtitle);
    headerLayout->addLayout(headerInfo, 1);

    chatLayout->addWidget(chatHeader);

    // Chat display
    chatDisplay = new QTextBrowser();
    chatDisplay->setObjectName("chatDisplay");
    chatDisplay->setOpenExternalLinks(false);
    chatDisplay->setOpenLinks(false);
    connect(chatDisplay, &QTextBrowser::anchorClicked, [this](const QUrl &url) {
        QDesktopServices::openUrl(url);
    });
    chatLayout->addWidget(chatDisplay, 1);

    // Input area
    QWidget *inputArea = new QWidget();
    inputArea->setObjectName("inputArea");
    QVBoxLayout *inputLayout = new QVBoxLayout(inputArea);
    inputLayout->setContentsMargins(16, 12, 16, 14);
    inputLayout->setSpacing(8);

    // Toolbar with text buttons
    QHBoxLayout *toolbar = new QHBoxLayout();
    toolbar->setSpacing(8);
    attachButton = new QPushButton("📎 Attach");
    attachButton->setObjectName("toolBtn");
    attachButton->setToolTip("Attach file");
    toolbar->addWidget(attachButton);

    urlButton = new QPushButton("🔗 Link");
    urlButton->setObjectName("toolBtn");
    urlButton->setToolTip("Share URL");
    toolbar->addWidget(urlButton);

    codeButton = new QPushButton("</> Code");
    codeButton->setObjectName("toolBtn");
    codeButton->setToolTip("Send code snippet");
    toolbar->addWidget(codeButton);

    openFolderButton = new QPushButton("📂 Files");
    openFolderButton->setObjectName("toolBtn");
    openFolderButton->setToolTip("Open received files folder");
    toolbar->addWidget(openFolderButton);

    toolbar->addStretch();
    QLabel *hint = new QLabel("Enter to send · Shift+Enter for new line");
    hint->setObjectName("inputHint");
    toolbar->addWidget(hint);
    inputLayout->addLayout(toolbar);

    // Input row
    QHBoxLayout *inputRow = new QHBoxLayout();
    inputRow->setSpacing(8);
    messageInput = new QTextEdit();
    messageInput->setObjectName("messageInput");
    messageInput->setPlaceholderText("Message Team Chat...");
    messageInput->setMaximumHeight(100);
    messageInput->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    connect(messageInput, &QTextEdit::textChanged, [this]() {
        QFontMetrics fm(messageInput->font());
        int lines = messageInput->document()->size().height();
        int h = fm.lineSpacing() * qBound(1, lines, 4) + 10;
        messageInput->setFixedHeight(h);
    });
    inputRow->addWidget(messageInput, 1);

    sendButton = new QPushButton("Send");
    sendButton->setObjectName("sendButton");
    sendButton->setFixedSize(70, 38);
    inputRow->addWidget(sendButton);

    inputLayout->addLayout(inputRow);
    chatLayout->addWidget(inputArea);

    mainLayout->addWidget(chatArea, 1);

    // Status bar
    statusBar()->setObjectName("statusBar");
    progressBar = new QProgressBar();
    progressBar->setVisible(false);
    progressBar->setMaximumWidth(150);
    statusLabel = new QLabel("● Ready");
    statusBar()->addPermanentWidget(statusLabel);
    statusBar()->addPermanentWidget(progressBar);

    // Menu bar
    QMenuBar *menuBar = this->menuBar();
    QMenu *fileMenu = menuBar->addMenu("&File");
    QAction *openFolderAct = fileMenu->addAction("Open Received Files");
    connect(openFolderAct, &QAction::triggered, this, &MainWindow::openReceivedFilesFolder);
    fileMenu->addSeparator();
    QAction *exitAct = fileMenu->addAction("Exit");
    connect(exitAct, &QAction::triggered, this, &QMainWindow::close);

    QMenu *settingsMenu = menuBar->addMenu("&Settings");
    QAction *setNameAct = settingsMenu->addAction("Change Username...");
    connect(setNameAct, &QAction::triggered, this, &MainWindow::setUsername);

    setUsernameButton = new QPushButton(this);
    setUsernameButton->hide();
}

void MainWindow::applyStyles()
{
    QString style = R"(
        * { font-family: "Segoe UI", "Roboto", sans-serif; font-size: 11pt; }
        #sidebar { background-color: #f8f9fa; border-right: 1px solid #e4e6e8; }
        #appName { font-size: 14pt; font-weight: 600; color: #0078d4; letter-spacing: 0.3px; padding: 0 4px; }
        #userChip { background-color: #ffffff; border: 1px solid #e4e6e8; border-radius: 8px; }
        #userAvatar { background-color: #0078d4; color: white; font-weight: 600; border-radius: 20px; padding: 6px; min-width: 28px; max-width: 28px; min-height: 28px; max-height: 28px; text-align: center; }
        #userName { font-size: 12pt; font-weight: 500; color: #202124; }
        #statusDot { background-color: #107c10; border-radius: 4px; min-width: 8px; max-width: 8px; min-height: 8px; max-height: 8px; }
        #sectionLabel { font-size: 10pt; font-weight: 600; color: #5e6c7a; letter-spacing: 0.5px; padding: 12px 4px 4px; }
        #conversationList { background: transparent; border: none; outline: none; font-size: 11pt; }
                    #conversationList::item {
                        padding: 0px;
                        margin-bottom: 2px;
                        border-radius: 6px;
                    }
                    #conversationList::item:hover {
                        background-color: rgba(0,120,212,0.08);
                    }
                    #conversationList::item:selected {
                        background-color: #0078d4;    /* full blue background */
                        color: white;
                    }
                    #conversationList::item:selected QLabel {
                        color: white;                 /* make text white when selected */
                    }
        #chatArea { background-color: #ffffff; }
        #chatHeader { background-color: #ffffff; border-bottom: 1px solid #e4e6e8; }
        #headerAvatar { background-color: #5c2d91; color: white; font-weight: 600; border-radius: 8px; padding: 8px; min-width: 36px; max-width: 36px; min-height: 36px; max-height: 36px; text-align: center; font-size: 14pt; }
        #chatTitle { font-size: 14pt; font-weight: 600; color: #202124; }
        #chatSubtitle { font-size: 11pt; color: #5e6c7a; }
        #chatDisplay { background: #ffffff; border: none; padding: 20px; font-size: 11pt; }
        #inputArea { background: #ffffff; border-top: 1px solid #e4e6e8; }
        #toolBtn { background: transparent; border: 1px solid #cccccc; border-radius: 4px; padding: 5px 12px; font-size: 11pt; }
        #toolBtn:hover { background-color: #f3f4f5; border-color: #0078d4; }
        #messageInput { background: #f8f9fa; border: 1px solid #e4e6e8; border-radius: 10px; padding: 8px 12px; font-size: 11pt; }
        #messageInput:focus { border-color: #0078d4; }
        #sendButton { background-color: #0078d4; color: white; border: none; border-radius: 6px; font-size: 12pt; font-weight: bold; }
        #sendButton:hover { background-color: #106ebe; }
        #inputHint { font-size: 10pt; color: #5e6c7a; }
        #statusBar { background: #f8f9fa; border-top: 1px solid #e4e6e8; font-size: 10pt; }
        #localUserLabel { font-size: 10pt; color: #5e6c7a; padding: 4px; }
        /* Message bubbles */
        .msg-bubble { padding: 10px 14px; border-radius: 14px; background: #f3f4f5; color: #202124; margin: 6px 0; display: inline-block; max-width: 80%; line-height: 1.4; }
        .msg-self { background: #0078d4; color: white; }
        .code-block { background: #1e1e2e; color: #cdd6f4; font-family: "Consolas", "Courier New", monospace; padding: 12px; border-radius: 8px; border-left: 3px solid #0078d4; white-space: pre-wrap; font-size: 10pt; }
    )";
    setStyleSheet(style);
}

// ==================== Conversation Management ====================

void MainWindow::addConversation(const Conversation &conv)
{
    QString identifier = (conv.type == TeamChat) ? "team" : conv.targetIp;
    if (conversationItems.contains(identifier)) return;

    conversations.append(conv);
    QListWidgetItem *item = new QListWidgetItem();
    item->setData(Qt::UserRole, identifier);

    QWidget *widget = new QWidget();
    widget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    QHBoxLayout *layout = new QHBoxLayout(widget);
    layout->setContentsMargins(12, 8, 12, 8);   // more horizontal padding, vertical 8px
    layout->setSpacing(10);

    QLabel *avatar = new QLabel(conv.type == TeamChat ? "T" : conv.name.left(2).toUpper());
    avatar->setFixedSize(32, 32);
    avatar->setAlignment(Qt::AlignCenter);
    avatar->setStyleSheet(conv.type == TeamChat ?
        "background:#5c2d91; color:white; border-radius:6px; font-weight:600;"
        : "background:#0078d4; color:white; border-radius:16px; font-weight:600;");
    layout->addWidget(avatar);

    QLabel *name = new QLabel(conv.name);
    name->setStyleSheet("font-size:12pt; color:#202124;");
    layout->addWidget(name);
    layout->addStretch();

    if (conv.type == PrivateChat) {
        QLabel *online = new QLabel();
        online->setObjectName("onlineIndicator");
        online->setFixedSize(8, 8);
        online->setStyleSheet("background:#107c10; border-radius:4px;");
        layout->addWidget(online);
    }

    widget->setLayout(layout);
    widget->setMinimumHeight(50);   // increased height

    item->setSizeHint(widget->sizeHint());
    conversationList->addItem(item);
    conversationList->setItemWidget(item, widget);
    conversationItems[identifier] = item;
}

void MainWindow::switchToConversation(const QString &identifier)
{
    for (auto &conv : conversations) {
        QString id = (conv.type == TeamChat) ? "team" : conv.targetIp;
        if (id == identifier) {
            currentConversation = &conv;
            break;
        }
    }
    if (!currentConversation) return;

    chatTitle->setText(currentConversation->name);
    if (currentConversation->type == TeamChat) {
        chatSubtitle->setText(QString("%1 members online").arg(knownUsers.size()));
    } else {
        bool online = userOnlineStatus.value(currentConversation->targetIp, false);
        chatSubtitle->setText(online ? "Online" : "Offline");
    }
    loadChatHistory(identifier);
    if (conversationItems.contains(identifier)) {
        conversationList->setCurrentItem(conversationItems[identifier]);
    }
    unreadCounts[identifier] = 0;
}

void MainWindow::loadChatHistory(const QString &identifier)
{
    chatDisplay->clear();
    if (chatHistory.contains(identifier)) {
        QString lastSender;
        for (const auto &msg : chatHistory[identifier]) {
            bool isSelf = (msg.first == "You");
            bool showSender = (currentConversation->type == TeamChat && !isSelf && msg.first != lastSender);
            appendChatMessage(msg.first, msg.second, false, isSelf, showSender);
            lastSender = msg.first;
        }
    }
    QScrollBar *sb = chatDisplay->verticalScrollBar();
    sb->setValue(sb->maximum());
}

void MainWindow::saveChatMessage(const QString &identifier, const QString &sender, const QString &message)
{
    chatHistory[identifier].append(qMakePair(sender, message));
}

void MainWindow::onConversationSelected(QListWidgetItem *current, QListWidgetItem *previous)
{
    Q_UNUSED(previous)
    if (!current) return;
    QString identifier = current->data(Qt::UserRole).toString();
    switchToConversation(identifier);
}

void MainWindow::updateUserStatus(const QString &ip, bool online)
{
    userOnlineStatus[ip] = online;
    if (conversationItems.contains(ip)) {
        QListWidgetItem *item = conversationItems[ip];
        QWidget *w = conversationList->itemWidget(item);
        if (w) {
            QLabel *onlineIndicator = w->findChild<QLabel*>("onlineIndicator");
            if (onlineIndicator) {
                onlineIndicator->setStyleSheet(online ? "background:#107c10; border-radius:4px;" : "border:1.5px solid #5e6c7a; border-radius:4px;");
            }
        }
    }
    if (currentConversation && currentConversation->type == TeamChat) {
        chatSubtitle->setText(QString("%1 members online").arg(knownUsers.size()));
    }
}

// ==================== Messaging ====================

void MainWindow::sendChatMessage()
{
    if (!currentConversation) return;
    QString msg = messageInput->toPlainText().trimmed();
    if (msg.isEmpty()) return;

    QString identifier;
    if (currentConversation->type == TeamChat) {
        netManager->sendMessageToAll(msg, "MSG");
        identifier = "team";
    } else {
        netManager->sendPrivateMessage(currentConversation->targetIp, msg, "MSG");
        identifier = currentConversation->targetIp;
    }

    saveChatMessage(identifier, "You", msg);
    appendChatMessage("You", msg, false, true, false);
    messageInput->clear();
}

void MainWindow::attachFile()
{
    if (!currentConversation) return;
    QStringList files = QFileDialog::getOpenFileNames(this, "Select Files");
    if (files.isEmpty()) return;

    QString identifier = (currentConversation->type == TeamChat) ? "team" : currentConversation->targetIp;
    for (const QString &path : files) {
        QFileInfo fi(path);
        qint64 size = fi.size();
        if (currentConversation->type == TeamChat) {
            QStringList users = netManager->getOnlineUsers();
            for (const QString &userStr : users) {
                QString ip = userStr.section('(', -1).section(')', 0, 0);
                fileClient->sendFile(ip, path);
            }
        } else {
            fileClient->sendFile(currentConversation->targetIp, path);
        }
        appendFileAttachment(fi.fileName(), size, true);
        saveChatMessage(identifier, "You", QString("[FILE] %1").arg(fi.fileName()));
    }
}

void MainWindow::shareUrl()
{
    QString url = QApplication::clipboard()->text();
    if (!url.startsWith("http")) {
        url = QInputDialog::getText(this, "Share URL", "Enter URL:");
    }
    if (url.isEmpty()) return;

    if (!currentConversation) return;
    QString identifier = (currentConversation->type == TeamChat) ? "team" : currentConversation->targetIp;
    appendUrlAttachment(url, "Shared link", true);
    QString msg = QString("[URL] %1").arg(url);
    saveChatMessage(identifier, "You", msg);
    QByteArray data;
    QDataStream stream(&data, QIODevice::WriteOnly);
    stream << QString("MSG") << myUsername << msg;
    if (currentConversation->type == TeamChat) {
        netManager->sendMessageToAll(msg, "MSG");
    } else {
        netManager->sendDataToUser(currentConversation->targetIp, data);
    }
}

void MainWindow::sendCodeSnippet()
{
    QString code = messageInput->toPlainText().trimmed();
    if (code.isEmpty()) {
        code = QInputDialog::getMultiLineText(this, "Code Snippet", "Paste your code:");
    }
    if (code.isEmpty()) return;

    if (!currentConversation) return;
    QString identifier;
    if (currentConversation->type == TeamChat) {
        netManager->sendMessageToAll(code, "CODE");
        identifier = "team";
    } else {
        netManager->sendPrivateMessage(currentConversation->targetIp, code, "CODE");
        identifier = currentConversation->targetIp;
    }
    saveChatMessage(identifier, "You", code);
    appendChatMessage("You", code, true, true, false);
    messageInput->clear();
}

// ==================== Message Display ====================

void MainWindow::appendChatMessage(const QString &sender, const QString &msg, bool isCode, bool isSelf, bool showSender)
{
    QString time = QDateTime::currentDateTime().toString("hh:mm");
    QString html = "<div style='display:flex; " + QString(isSelf ? "justify-content:flex-end;" : "") + " margin:6px 0;'>";

    // No avatar — just the message column
    html += "<div style='flex:1; max-width:80%;'>";

    // Show sender name and time (team chat only)
    if (showSender && currentConversation && currentConversation->type == TeamChat) {
        html += QString("<div style='display:flex; align-items:center; gap:6px; margin-bottom:2px;'>"
                        "<span style='font-weight:600;'>%1</span>"
                        "<span style='font-size:10pt; color:#5e6c7a;'>%2</span></div>")
                .arg(sender).arg(time);
    } else if (isSelf) {
        // Own messages: time on the right
        html += QString("<div style='display:flex; justify-content:flex-end; margin-bottom:2px;'><span style='font-size:10pt; color:#5e6c7a;'>%1</span></div>").arg(time);
    } else {
        // Others in private chat: only time
        html += QString("<div style='margin-bottom:2px;'><span style='font-size:10pt; color:#5e6c7a;'>%1</span></div>").arg(time);
    }

    if (isCode) {
        html += QString("<pre class='code-block'>%1</pre>").arg(msg.toHtmlEscaped());
    } else {
        html += QString("<div class='msg-bubble %1'>%2</div>")
                .arg(isSelf ? "msg-self" : "")
                .arg(msg.toHtmlEscaped());
    }
    html += "</div></div>";
    chatDisplay->append(html);
}

void MainWindow::appendFileAttachment(const QString &fileName, qint64 size, bool isSelf)
{
    QString time = QDateTime::currentDateTime().toString("hh:mm");
    QString sizeStr = size > 1024*1024 ? QString::number(size/(1024*1024.0), 'f', 1) + " MB"
                                      : QString::number(size/1024.0, 'f', 1) + " KB";
    QString senderName = isSelf ? "You" : "Sender";
    QString html = QString("<div style='display:flex; %2 margin:6px 0;'>"
                           "<div style='min-width:40px;'><div style='background:%1; width:32px; height:32px; border-radius:50%%; display:flex; align-items:center; justify-content:center; color:white; font-weight:600;'>%3</div></div>"
                           "<div><div style='display:flex; align-items:center; gap:6px; margin-bottom:2px;'><span style='font-weight:600;'>%4</span><span style='font-size:10pt; color:#5e6c7a;'>%5</span></div>"
                           "<div style='background:#f3f4f5; border:1px solid #e4e6e8; border-radius:10px; padding:10px; display:inline-block;'>"
                           "<div style='display:flex; gap:10px;'><div style='background:#faeeda; color:#854f0b; padding:8px; border-radius:8px;'>📄</div>"
                           "<div><div style='font-weight:500;'>%6</div><div style='font-size:10pt; color:#5e6c7a;'>%7</div></div></div></div></div></div>")
                   .arg(isSelf ? "#0078d4" : "#5c2d91")
                   .arg(isSelf ? "justify-content:flex-end;" : "")
                   .arg(senderName.left(2).toUpper())
                   .arg(senderName)
                   .arg(time)
                   .arg(fileName)
                   .arg(sizeStr);
    chatDisplay->append(html);
}

void MainWindow::appendUrlAttachment(const QString &url, const QString &description, bool isSelf)
{
    QString time = QDateTime::currentDateTime().toString("hh:mm");
    QString senderName = isSelf ? "You" : "Sender";
    QString html = QString("<div style='display:flex; %2 margin:6px 0;'>"
                           "<div style='min-width:40px;'><div style='background:%1; width:32px; height:32px; border-radius:50%%; display:flex; align-items:center; justify-content:center; color:white; font-weight:600;'>%3</div></div>"
                           "<div><div style='display:flex; align-items:center; gap:6px; margin-bottom:2px;'><span style='font-weight:600;'>%4</span><span style='font-size:10pt; color:#5e6c7a;'>%5</span></div>"
                           "<div style='background:#f3f4f5; border:1px solid #e4e6e8; border-radius:10px; padding:10px; display:inline-block;'>"
                           "<div style='display:flex; gap:10px;'><div style='background:#e6f1fb; color:#0078d4; padding:8px; border-radius:8px;'>🔗</div>"
                           "<div><div style='font-weight:500;'><a href='%6' style='text-decoration:none; color:#0078d4;'>%6</a></div><div style='font-size:10pt; color:#5e6c7a;'>%7</div></div></div></div></div></div>")
                   .arg(isSelf ? "#0078d4" : "#5c2d91")
                   .arg(isSelf ? "justify-content:flex-end;" : "")
                   .arg(senderName.left(2).toUpper())
                   .arg(senderName)
                   .arg(time)
                   .arg(url)
                   .arg(description);
    chatDisplay->append(html);
}

// ==================== Network Slots ====================

void MainWindow::onUserDiscovered(const QString &username, const QString &ip)
{
    knownUsers[ip] = username;
    usernameToIp[username] = ip;

    bool exists = false;
    for (const auto &conv : conversations) {
        if (conv.type == PrivateChat && conv.targetIp == ip) {
            exists = true;
            break;
        }
    }
    if (!exists) {
        Conversation privConv;
        privConv.type = PrivateChat;
        privConv.name = username;
        privConv.targetIp = ip;
        addConversation(privConv);
    }
    updateUserStatus(ip, true);
}

void MainWindow::onUserRemoved(const QString &ip)
{
    updateUserStatus(ip, false);
    knownUsers.remove(ip);
}

void MainWindow::onMessageReceived(const QString &sender, const QString &target, const QString &content, const QString &type)
{
    if (sender == myUsername) return;
    bool isCode = (type == "CODE");

    QString identifier;
    if (target == "TEAM") {
        identifier = "team";
    } else {
        // target is the recipient's IP (or username). We'll use it as identifier.
        identifier = target;
        // Ensure private conversation exists
        bool exists = false;
        for (const auto &conv : conversations) {
            if (conv.type == PrivateChat && conv.targetIp == identifier) {
                exists = true;
                break;
            }
        }
        if (!exists) {
            // The sender's IP might be the target? Actually target is the recipient IP.
            // We need to map sender to IP if target is not IP.
            QString ip = usernameToIp.value(sender, "");
            if (!ip.isEmpty() && ip != identifier) {
                identifier = ip;
            }
        }
    }

    addMessageToConversation(identifier, sender, content, isCode);
}

void MainWindow::addMessageToConversation(const QString &identifier, const QString &sender, const QString &content, bool isCode)
{
    saveChatMessage(identifier, sender, content);
    if (currentConversation) {
        QString currentId = (currentConversation->type == TeamChat) ? "team" : currentConversation->targetIp;
        if (currentId == identifier) {
            bool showSender = (currentConversation->type == TeamChat);
            appendChatMessage(sender, content, isCode, false, showSender);
        } else {
            unreadCounts[identifier]++;
            showTrayNotification(sender, content);
        }
    }
}

void MainWindow::onConnectionStatusChanged(const QString &ip, bool connected)
{
    updateUserStatus(ip, connected);
    statusLabel->setText(connected ? "● Connected" : "● Disconnected");
}

void MainWindow::onFileTransferRequest(const QString &sender, const QString &fileName, qint64 size)
{
    Q_UNUSED(size)

    // Determine which conversation this belongs to
    QString ip = usernameToIp.value(sender, "");
    QString identifier = ip.isEmpty() ? "team" : ip;

    // Save to history
    saveChatMessage(identifier, sender, QString("[FILE] %1").arg(fileName));

    // If this conversation is active, display the attachment bubble
    if (currentConversation) {
        QString currentId = (currentConversation->type == TeamChat) ? "team" : currentConversation->targetIp;
        if (currentId == identifier) {
            appendFileAttachment(fileName, size, false);
        } else {
            unreadCounts[identifier]++;
        }
    }

    // Also show tray notification (optional)
    showTrayNotification("Incoming File", QString("%1 is sending %2").arg(sender, fileName));
}

void MainWindow::onFileReceived(const QString &fileName)
{
    // This signal is emitted by FileServer with the saved file name
    // We need to figure out which conversation to put it in.
    // Since we don't have sender info here, we'll default to team for now.
    // For a better approach, we could store pending file info with sender.

    QString identifier = "team";  // You can improve this by storing sender in FileServer

    QString displayMsg = fileName;
    if (!fileName.startsWith("Completed:")) {
        displayMsg = QString("📁 Received: %1").arg(fileName);
        showTrayNotification("File Received", fileName);
    } else {
        displayMsg = fileName;  // Already has "Completed: " prefix
    }

    // Save to team chat history
    saveChatMessage(identifier, "System", displayMsg);

    // Display if team chat is active
    if (currentConversation && currentConversation->type == TeamChat) {
        appendChatMessage("System", displayMsg, false, false, false);
    }

    progressBar->setVisible(false);
}

void MainWindow::onFileTransferProgress(qint64 sent, qint64 total)
{
    progressBar->setVisible(true);
    progressBar->setMaximum(total);
    progressBar->setValue(sent);
}

void MainWindow::onFileTransferComplete() { progressBar->setVisible(false); }
void MainWindow::onFileTransferError(const QString &error) { QMessageBox::warning(this, "Transfer Error", error); }
void MainWindow::onServerStarted(quint16 port) { statusBar()->showMessage(QString("Server on port %1").arg(port), 2000); }
void MainWindow::onServerStartFailed(const QString &reason) { QMessageBox::critical(this, "Error", reason); }

void MainWindow::openReceivedFilesFolder()
{
    QString path = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/MarknStamp_Share";
    QDir().mkpath(path);
    QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

void MainWindow::setUsername()
{
    bool ok;
    QString newName = QInputDialog::getText(this, "Change Username", "Enter new name:", QLineEdit::Normal, myUsername, &ok);
    if (ok && !newName.isEmpty()) {
        myUsername = newName;
        QSettings settings("MarknStamp", "Share");
        settings.setValue("username", myUsername);
        netManager->setUsername(myUsername);
        fileClient->setUsername(myUsername);
        localUserLabel->setText(QString("You: %1").arg(myUsername));
    }
}

void MainWindow::showTrayNotification(const QString &title, const QString &message)
{
    trayIcon->showMessage(title, message, QSystemTrayIcon::Information, 2000);
}
