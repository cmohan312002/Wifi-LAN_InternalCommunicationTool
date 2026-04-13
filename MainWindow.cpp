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
#include <QTextCursor>
#include <QTextDocument>

// ---------------------------------------------------------------------------
//  Normalize IPv6-mapped IPv4 addresses like "::ffff:192.168.1.5"
//  to plain "192.168.1.5" so they match keys stored from UDP datagrams.
// ---------------------------------------------------------------------------
static QString normalizeIp(const QString &raw)
{
    if (raw.startsWith("::ffff:", Qt::CaseInsensitive))
        return raw.mid(7);
    return raw;
}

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
    trayIcon->setIcon(QIcon("app_icon.ico"));
    trayIcon->show();

    // Add Team Chat
    Conversation teamConv;
    teamConv.type     = TeamChat;
    teamConv.name     = "Team Chat";
    teamConv.targetIp = "";
    addConversation(teamConv);
    switchToConversation("team");

    // UI signals
    connect(sendButton,        &QPushButton::clicked, this, &MainWindow::sendChatMessage);
    connect(attachButton,      &QPushButton::clicked, this, &MainWindow::attachFile);
    connect(urlButton,         &QPushButton::clicked, this, &MainWindow::shareUrl);
    connect(codeButton,        &QPushButton::clicked, this, &MainWindow::sendCodeSnippet);
    connect(openFolderButton,  &QPushButton::clicked, this, &MainWindow::openReceivedFilesFolder);
    connect(setUsernameButton, &QPushButton::clicked, this, &MainWindow::setUsername);
    connect(conversationList,  &QListWidget::currentItemChanged, this, &MainWindow::onConversationSelected);

    // Network signals
    connect(netManager, &NetworkManager::userDiscovered,          this, &MainWindow::onUserDiscovered);
    connect(netManager, &NetworkManager::userRemoved,             this, &MainWindow::onUserRemoved);
    connect(netManager, &NetworkManager::messageReceived,         this, &MainWindow::onMessageReceived);
    connect(netManager, &NetworkManager::connectionStatusChanged, this, &MainWindow::onConnectionStatusChanged);

    // FileServer signals (updated signature with sender info)
    connect(fileServer, &FileServer::fileTransferStarted, this, &MainWindow::onFileTransferStarted);
    connect(fileServer, &FileServer::fileReceived,        this, &MainWindow::onFileReceived);
    connect(fileServer, &FileServer::serverStarted,       this, &MainWindow::onServerStarted);
    connect(fileServer, &FileServer::serverStartFailed,   this, &MainWindow::onServerStartFailed);
    connect(fileServer, &FileServer::receiveProgress,     this, &MainWindow::onFileTransferProgress);

    // FileClient signals
    connect(fileClient, &FileClient::transferProgress, this, &MainWindow::onFileTransferProgress);
    connect(fileClient, &FileClient::transferComplete, this, &MainWindow::onFileTransferComplete);
    connect(fileClient, &FileClient::errorOccurred,    this, &MainWindow::onFileTransferError);

    netManager->setUsername(myUsername);
    netManager->startDiscovery();
    fileServer->startServer(17117, 5);
}

MainWindow::~MainWindow() { trayIcon->hide(); }

// ==================== UI Setup ====================

void MainWindow::setupUi()
{
    QWidget *central = new QWidget(this);
    setCentralWidget(central);
    QHBoxLayout *mainLayout = new QHBoxLayout(central);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    // ---- Sidebar ----
    QWidget *sidebar = new QWidget();
    sidebar->setFixedWidth(260);
    sidebar->setObjectName("sidebar");
    QVBoxLayout *sidebarLayout = new QVBoxLayout(sidebar);
    sidebarLayout->setContentsMargins(12, 16, 12, 12);
    sidebarLayout->setSpacing(8);

    QLabel *appName = new QLabel("MarknStamp Share");
    appName->setObjectName("appName");
    sidebarLayout->addWidget(appName);

    QWidget *userChip = new QWidget();
    userChip->setObjectName("userChip");
    QHBoxLayout *chipLayout = new QHBoxLayout(userChip);
    chipLayout->setContentsMargins(10, 8, 10, 8);
    QLabel *avLabel = new QLabel(myUsername.left(2).toUpper());
    avLabel->setObjectName("userAvatar");
    chipLayout->addWidget(avLabel);
    QLabel *uName = new QLabel(myUsername);
    uName->setObjectName("userName");
    chipLayout->addWidget(uName);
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

    // ---- Chat area ----
    QWidget *chatArea = new QWidget();
    chatArea->setObjectName("chatArea");
    QVBoxLayout *chatLayout = new QVBoxLayout(chatArea);
    chatLayout->setContentsMargins(0, 0, 0, 0);
    chatLayout->setSpacing(0);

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
    chatTitle    = new QLabel("Team Chat");
    chatTitle->setObjectName("chatTitle");
    chatSubtitle = new QLabel("0 members online");
    chatSubtitle->setObjectName("chatSubtitle");
    headerInfo->addWidget(chatTitle);
    headerInfo->addWidget(chatSubtitle);
    headerLayout->addLayout(headerInfo, 1);
    chatLayout->addWidget(chatHeader);

    // ---- Chat display ----
    // Use QTextEdit in read-only mode instead of QTextBrowser.
    // QTextBrowser wraps every append() in a <p> and applies link-colour
    // highlighting to all content. QTextEdit read-only gives us a clean
    // canvas where insertHtml() at the cursor lands exactly where we want.
    chatDisplay = new QTextEdit();
    chatDisplay->setObjectName("chatDisplay");
    chatDisplay->setReadOnly(true);
    chatDisplay->setFrameShape(QFrame::NoFrame);
    // Disable the default blue link/selection highlight
    QPalette p = chatDisplay->palette();
    p.setColor(QPalette::Highlight,     QColor("#d0e8ff"));
    p.setColor(QPalette::HighlightedText, QColor("#202124"));
    chatDisplay->setPalette(p);
    chatLayout->addWidget(chatDisplay, 1);

    // ---- Input area ----
    QWidget *inputArea = new QWidget();
    inputArea->setObjectName("inputArea");
    QVBoxLayout *inputLayout = new QVBoxLayout(inputArea);
    inputLayout->setContentsMargins(16, 12, 16, 14);
    inputLayout->setSpacing(8);

    QHBoxLayout *toolbar = new QHBoxLayout();
    toolbar->setSpacing(8);

    attachButton     = new QPushButton("📎 Attach");  attachButton->setObjectName("toolBtn");
    urlButton        = new QPushButton("🔗 Link");     urlButton->setObjectName("toolBtn");
    codeButton       = new QPushButton("</> Code");    codeButton->setObjectName("toolBtn");
    openFolderButton = new QPushButton("📂 Files");    openFolderButton->setObjectName("toolBtn");

    toolbar->addWidget(attachButton);
    toolbar->addWidget(urlButton);
    toolbar->addWidget(codeButton);
    toolbar->addWidget(openFolderButton);
    toolbar->addStretch();
    QLabel *hint = new QLabel("Enter to send · Shift+Enter for new line");
    hint->setObjectName("inputHint");
    toolbar->addWidget(hint);
    inputLayout->addLayout(toolbar);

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

    // ---- Status bar ----
    statusBar()->setObjectName("statusBar");
    progressBar = new QProgressBar();
    progressBar->setVisible(false);
    progressBar->setMaximumWidth(150);
    statusLabel = new QLabel("● Ready");
    statusBar()->addPermanentWidget(statusLabel);
    statusBar()->addPermanentWidget(progressBar);

    // ---- Menu bar ----
    QMenuBar *mb = this->menuBar();
    QMenu *fileMenu = mb->addMenu("&File");
    connect(fileMenu->addAction("Open Received Files"), &QAction::triggered, this, &MainWindow::openReceivedFilesFolder);
    fileMenu->addSeparator();
    connect(fileMenu->addAction("Exit"), &QAction::triggered, this, &QMainWindow::close);
    QMenu *settingsMenu = mb->addMenu("&Settings");
    connect(settingsMenu->addAction("Change Username..."), &QAction::triggered, this, &MainWindow::setUsername);

    setUsernameButton = new QPushButton(this);
    setUsernameButton->hide();
}

void MainWindow::applyStyles()
{
    setStyleSheet(R"(
        * { font-family: "Segoe UI", sans-serif; font-size: 11pt; color: #202124; }

        /* ---- Sidebar ---- */
        #sidebar        { background: #f4f5f7; border-right: 1px solid #dde1e7; }
        #appName        { font-size: 15pt; font-weight: 700; color: #0052cc;
                          letter-spacing: 0.2px; padding: 0 4px; }
        #userChip       { background: #ffffff; border: 1px solid #dde1e7;
                          border-radius: 10px; }
        #userAvatar     { background: #0052cc; color: white; font-weight: 700;
                          border-radius: 18px; padding: 5px;
                          min-width: 30px; max-width: 30px;
                          min-height: 30px; max-height: 30px;
                          qproperty-alignment: AlignCenter; }
        #userName       { font-size: 12pt; font-weight: 600; color: #172b4d; }
        #statusDot      { background: #36b37e; border-radius: 4px;
                          min-width: 8px; max-width: 8px;
                          min-height: 8px; max-height: 8px; }
        #sectionLabel   { font-size: 9pt; font-weight: 700; color: #7a869a;
                          letter-spacing: 0.8px; padding: 14px 4px 4px; }
        #conversationList               { background: transparent; border: none; }
        #conversationList::item         { padding: 0; margin-bottom: 2px;
                                          border-radius: 8px; }
        #conversationList::item:hover   { background: rgba(0,82,204,0.07); }
        #conversationList::item:selected{ background: #0052cc; color: white; }
        #localUserLabel { font-size: 10pt; color: #7a869a; padding: 4px; }

        /* ---- Chat area ---- */
        #chatArea    { background: #ffffff; }
        #chatHeader  { background: #ffffff; border-bottom: 1px solid #dde1e7; }
        #headerAvatar{ background: #403294; color: white; font-weight: 700;
                       border-radius: 8px; padding: 7px;
                       min-width: 36px; max-width: 36px;
                       min-height: 36px; max-height: 36px;
                       font-size: 15pt;
                       qproperty-alignment: AlignCenter; }
        #chatTitle   { font-size: 14pt; font-weight: 700; color: #172b4d; }
        #chatSubtitle{ font-size: 10pt; color: #7a869a; }
        #chatDisplay { background: #ffffff; border: none;
                       padding: 16px 20px; font-size: 11pt; }

        /* ---- Input ---- */
        #inputArea    { background: #ffffff; border-top: 1px solid #dde1e7; }
        #toolBtn      { background: transparent; border: 1px solid #c1c7d0;
                        border-radius: 6px; padding: 5px 12px;
                        color: #42526e; font-size: 10pt; }
        #toolBtn:hover{ background: #f4f5f7; border-color: #0052cc; color: #0052cc; }
        #messageInput { background: #f4f5f7; border: 1.5px solid #dde1e7;
                        border-radius: 10px; padding: 8px 12px; font-size: 11pt;
                        color: #172b4d; }
        #messageInput:focus { border-color: #0052cc;
                              background: #ffffff; }
        #sendButton   { background: #0052cc; color: white; border: none;
                        border-radius: 8px; font-size: 11pt; font-weight: 600; }
        #sendButton:hover  { background: #0065ff; }
        #sendButton:pressed{ background: #003fa3; }
        #inputHint    { font-size: 9pt; color: #97a0af; }

        /* ---- Status bar ---- */
        #statusBar{ background: #f4f5f7; border-top: 1px solid #dde1e7;
                    font-size: 10pt; color: #7a869a; }
    )");
}

// ==================== Conversation Management ====================

void MainWindow::addConversation(const Conversation &conv)
{
    QString identifier = (conv.type == TeamChat) ? "team" : conv.targetIp;
    // FIX: strict dedup — never add twice
    if (conversationItems.contains(identifier)) return;

    conversations.append(conv);

    QListWidgetItem *item = new QListWidgetItem();
    item->setData(Qt::UserRole, identifier);

    QWidget *widget = new QWidget();
    widget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    QHBoxLayout *layout = new QHBoxLayout(widget);
    layout->setContentsMargins(10, 7, 10, 7);
    layout->setSpacing(10);

    QLabel *av = new QLabel(conv.type == TeamChat ? "T" : conv.name.left(2).toUpper());
    av->setFixedSize(34, 34);
    av->setAlignment(Qt::AlignCenter);
    av->setStyleSheet(conv.type == TeamChat
        ? "background:#403294; color:white; border-radius:8px; font-weight:700; font-size:11pt;"
        : "background:#0052cc; color:white; border-radius:17px; font-weight:700; font-size:11pt;");
    layout->addWidget(av);

    QLabel *nm = new QLabel(conv.name);
    nm->setStyleSheet("font-size:11pt; font-weight:500; color:#172b4d;");
    layout->addWidget(nm);
    layout->addStretch();

    if (conv.type == PrivateChat) {
        QLabel *dot = new QLabel();
        dot->setObjectName("onlineIndicator");
        dot->setFixedSize(8, 8);
        dot->setStyleSheet("background:#36b37e; border-radius:4px;");
        layout->addWidget(dot);
    }

    widget->setLayout(layout);
    widget->setMinimumHeight(50);
    item->setSizeHint(widget->sizeHint());
    conversationList->addItem(item);
    conversationList->setItemWidget(item, widget);
    conversationItems[identifier] = item;
}

void MainWindow::switchToConversation(const QString &identifier)
{
    currentConversation = nullptr;
    for (auto &conv : conversations) {
        QString id = (conv.type == TeamChat) ? "team" : conv.targetIp;
        if (id == identifier) { currentConversation = &conv; break; }
    }
    if (!currentConversation) return;

    chatTitle->setText(currentConversation->name);
    chatSubtitle->setText(
        currentConversation->type == TeamChat
        ? QString("%1 members online").arg(knownUsers.size())
        : (userOnlineStatus.value(currentConversation->targetIp, false) ? "● Online" : "○ Offline"));

    messageInput->setPlaceholderText(
        QString("Message %1...").arg(currentConversation->name));

    loadChatHistory(identifier);
    if (conversationItems.contains(identifier))
        conversationList->setCurrentItem(conversationItems[identifier]);
    unreadCounts[identifier] = 0;
}

void MainWindow::loadChatHistory(const QString &identifier)
{
    chatDisplay->clear();
    if (!chatHistory.contains(identifier)) return;

    QString lastSender;
    for (const auto &entry : chatHistory[identifier]) {
        bool isSelf     = (entry.first == "You");
        bool showSender = currentConversation
                          && currentConversation->type == TeamChat
                          && !isSelf
                          && entry.first != lastSender;
        appendChatMessage(entry.first, entry.second, false, isSelf, showSender);
        lastSender = entry.first;
    }
    scrollToBottom();
}

void MainWindow::saveChatMessage(const QString &identifier,
                                 const QString &sender,
                                 const QString &message)
{
    chatHistory[identifier].append(qMakePair(sender, message));
}

void MainWindow::onConversationSelected(QListWidgetItem *current, QListWidgetItem *)
{
    if (!current) return;
    switchToConversation(current->data(Qt::UserRole).toString());
}

void MainWindow::updateUserStatus(const QString &ip, bool online)
{
    userOnlineStatus[ip] = online;
    if (conversationItems.contains(ip)) {
        QWidget *w = conversationList->itemWidget(conversationItems[ip]);
        if (w) {
            QLabel *dot = w->findChild<QLabel*>("onlineIndicator");
            if (dot)
                dot->setStyleSheet(online
                    ? "background:#36b37e; border-radius:4px;"
                    : "background:#97a0af; border-radius:4px;");
        }
    }
    if (currentConversation) {
        if (currentConversation->type == TeamChat)
            chatSubtitle->setText(QString("%1 members online").arg(knownUsers.size()));
        else if (currentConversation->targetIp == ip)
            chatSubtitle->setText(online ? "● Online" : "○ Offline");
    }
}

void MainWindow::scrollToBottom()
{
    QScrollBar *sb = chatDisplay->verticalScrollBar();
    sb->setValue(sb->maximum());
}

// ==================== Message Display ====================
//
//  KEY FIX — use insertHtml() at a cursor positioned at the document end,
//  NOT append(). append() wraps content in <p> tags and triggers Qt's
//  paragraph-level blue highlight on the last block. insertHtml() gives
//  us raw placement without that artifact.
//
//  Alignment: pure HTML <table> layout because QTextEdit's HTML engine
//  does not support CSS flexbox or float. The table has two cells:
//   isSelf  → [empty 35%] [bubble 65%] — right side
//   !isSelf → [bubble 65%] [empty 35%] — left side

void MainWindow::appendChatMessage(const QString &sender, const QString &msg,
                                   bool isCode, bool isSelf, bool showSender)
{
    const QString time = QDateTime::currentDateTime().toString("h:mm AP");

    // ---- Helper to build the bubble content ----
    auto buildBubble = [&](const QString &bgColor, const QString &textColor, const QString &borderRadius) {
        if (isCode) {
            return QString(
                "<div style='background:#1e1e2e; color:#cdd6f4; "
                "font-family:Consolas,Courier New,monospace; font-size:10pt; "
                "padding:12px 14px; border-radius:8px; "
                "border-left:3px solid #0052cc; "
                "white-space:pre-wrap; margin:0;'>%1</div>"
            ).arg(msg.toHtmlEscaped());
        } else {
            return QString(
                "<div style='background:%1; color:%2; "
                "padding:9px 14px; border-radius:%3; font-size:11pt; "
                "line-height:1.45; display:inline-block; max-width:100%%;'>%4</div>"
            ).arg(bgColor, textColor, borderRadius, msg.toHtmlEscaped());
        }
    };

    QString bubbleHtml;
    QString headerHtml;

    if (showSender) {
        // Team chat & sender changed → show sender name + time on one line
        headerHtml = QString(
            "<div style='margin-bottom:3px;'>"
            "<span style='font-weight:600; color:#172b4d; font-size:10pt;'>%1 &nbsp;</span>"
            "<span style='color:#97a0af; font-size:9pt; margin-left:8px;'>%2</span>"
            "</div>"
        ).arg(sender.toHtmlEscaped(), time);
        bubbleHtml = buildBubble("#f0f2f5", "#172b4d", "4px 16px 16px 16px");
    } else if (isSelf) {
        // Own message: bubble on right, time below (right-aligned)
        headerHtml = "";
        bubbleHtml = buildBubble("#0052cc", "#ffffff", "16px 4px 16px 16px");
    } else {
        // Private chat (or same sender in team) → only time above bubble
        headerHtml = QString(
            "<div style='margin-bottom:3px;'>"
            "<span style='color:#97a0af; font-size:9pt;'>%1</span>"
            "</div>"
        ).arg(time);
        bubbleHtml = buildBubble("#f0f2f5", "#172b4d", "4px 16px 16px 16px");
    }

    // ---- Layout using table (left / right alignment) ----
    QString fullHtml;
    if (isSelf) {
        fullHtml = QString(
            "<table width='100%' cellpadding='0' cellspacing='0'>"
            "<tr><td width='30%'></td>"
            "<td width='70%' align='right' style='padding:3px 6px;'>"
            "%1"
            "<div style='font-size:9pt; color:#97a0af; margin-top:3px; text-align:right;'>%2</div>"
            "</td></tr></table>"
        ).arg(bubbleHtml, time);
    } else {
        fullHtml = QString(
            "<table width='100%' cellpadding='0' cellspacing='0'>"
            "<tr>"
            "<td width='70%' align='left' style='padding:3px 6px;'>"
            "%1%2"
            "</td>"
            "<td width='30%'></td>"
            "</tr></table>"
        ).arg(headerHtml, bubbleHtml);
    }

    QTextCursor cur = chatDisplay->textCursor();
    cur.movePosition(QTextCursor::End);
    cur.insertHtml(fullHtml + "<br/>");
    scrollToBottom();
}
void MainWindow::appendFileAttachment(const QString &fileName, qint64 size, bool isSelf)
{
    const QString time    = QDateTime::currentDateTime().toString("h:mm AP");
    const QString sizeStr = size > 1024*1024
                            ? QString::number(size / (1024.0*1024.0), 'f', 1) + " MB"
                            : QString::number(size / 1024.0, 'f', 1) + " KB";

    // File card — clean, no blue highlight
    const QString card = QString(
        "<table cellpadding='0' cellspacing='0' style='"
        "background:%1; border:1px solid %2; border-radius:10px; padding:10px;'>"
        "<tr valign='middle'>"
        "<td style='background:#fff8ec; border-radius:8px; padding:10px; "
        "font-size:20pt; color:#de7921; width:44px; text-align:center;'>📄</td>"
        "<td style='padding-left:12px;'>"
        "<div style='font-weight:600; font-size:11pt; color:%3;'>%4</div>"
        "<div style='font-size:9pt; color:#97a0af; margin-top:2px;'>%5</div>"
        "</td></tr></table>")
        .arg(isSelf ? "#e8f0fe" : "#f4f5f7",
             isSelf ? "#b3cbf7" : "#dde1e7",
             isSelf ? "#172b4d" : "#172b4d",
             fileName.toHtmlEscaped(), sizeStr);

    const QString timeHtml = QString(
        "<div style='font-size:9pt; color:#97a0af; margin-top:4px; %1'>%2</div>")
        .arg(isSelf ? "text-align:right;" : "", time);

    QString html;
    if (isSelf) {
        html = QString(
            "<table width='100%' cellpadding='0' cellspacing='0'>"
            "<tr><td width='20%'></td>"
            "<td width='80%' align='right' style='padding:3px 6px;'>%1%2</td>"
            "</tr></table>").arg(card, timeHtml);
    } else {
        html = QString(
            "<table width='100%' cellpadding='0' cellspacing='0'>"
            "<tr>"
            "<td width='80%' align='left' style='padding:3px 6px;'>%1%2</td>"
            "<td width='20%'></td>"
            "</tr></table>").arg(card, timeHtml);
    }

    QTextCursor cur = chatDisplay->textCursor();
    cur.movePosition(QTextCursor::End);
    cur.insertHtml(html + "<br/>");
    scrollToBottom();
}

void MainWindow::appendUrlAttachment(const QString &url, const QString &description, bool isSelf)
{
    const QString time = QDateTime::currentDateTime().toString("h:mm AP");

    const QString card = QString(
        "<table cellpadding='0' cellspacing='0' style='"
        "background:#e8f4ff; border:1px solid #b3d9f7; border-radius:10px; padding:10px;'>"
        "<tr valign='middle'>"
        "<td style='background:#d0eaff; border-radius:8px; padding:10px; "
        "font-size:20pt; color:#0052cc; width:44px; text-align:center;'>🔗</td>"
        "<td style='padding-left:12px;'>"
        "<div style='font-size:11pt;'>"
        "<a href='%1' style='color:#0052cc; text-decoration:none; font-weight:500;'>%1</a>"
        "</div>"
        "<div style='font-size:9pt; color:#97a0af; margin-top:2px;'>%2</div>"
        "</td></tr></table>")
        .arg(url.toHtmlEscaped(), description.toHtmlEscaped());

    const QString timeHtml = QString(
        "<div style='font-size:9pt; color:#97a0af; margin-top:4px; %1'>%2</div>")
        .arg(isSelf ? "text-align:right;" : "", time);

    QString html;
    if (isSelf) {
        html = QString(
            "<table width='100%' cellpadding='0' cellspacing='0'>"
            "<tr><td width='20%'></td>"
            "<td width='80%' align='right' style='padding:3px 6px;'>%1%2</td>"
            "</tr></table>").arg(card, timeHtml);
    } else {
        html = QString(
            "<table width='100%' cellpadding='0' cellspacing='0'>"
            "<tr>"
            "<td width='80%' align='left' style='padding:3px 6px;'>%1%2</td>"
            "<td width='20%'></td>"
            "</tr></table>").arg(card, timeHtml);
    }

    QTextCursor cur = chatDisplay->textCursor();
    cur.movePosition(QTextCursor::End);
    cur.insertHtml(html + "<br/>");
    scrollToBottom();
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
        if (currentConversation->type == TeamChat) {
            for (const QString &userStr : netManager->getOnlineUsers()) {
                QString ip = userStr.section('(', -1).section(')', 0, 0).trimmed();
                fileClient->sendFile(ip, path);
            }
        } else {
            // Private: send ONLY to this conversation's peer
            fileClient->sendFile(currentConversation->targetIp, path);
        }
        appendFileAttachment(fi.fileName(), fi.size(), true);
        saveChatMessage(identifier, "You", QString("[FILE] %1").arg(fi.fileName()));
    }
}

void MainWindow::shareUrl()
{
    QString url = QApplication::clipboard()->text();
    if (!url.startsWith("http"))
        url = QInputDialog::getText(this, "Share URL", "Enter URL:");
    if (url.isEmpty() || !currentConversation) return;

    QString identifier = (currentConversation->type == TeamChat) ? "team" : currentConversation->targetIp;
    QString msg        = QString("[URL] %1").arg(url);

    appendUrlAttachment(url, "Shared link", true);
    saveChatMessage(identifier, "You", msg);

    if (currentConversation->type == TeamChat)
        netManager->sendMessageToAll(msg, "MSG");
    else
        netManager->sendPrivateMessage(currentConversation->targetIp, msg, "MSG");
}

void MainWindow::sendCodeSnippet()
{
    QString code = messageInput->toPlainText().trimmed();
    if (code.isEmpty())
        code = QInputDialog::getMultiLineText(this, "Code Snippet", "Paste your code:");
    if (code.isEmpty() || !currentConversation) return;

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

// ==================== Network Slots ====================

void MainWindow::onUserDiscovered(const QString &username, const QString &ip)
{
    // FIX: normalize IPv6-mapped addresses before any lookup
    const QString normIp = normalizeIp(ip);

    // FIX: if we already have this exact IP+username pair, only refresh status
    if (knownUsers.contains(normIp) && knownUsers[normIp] == username) {
        updateUserStatus(normIp, true);
        return;
    }

    knownUsers[normIp]      = username;
    usernameToIp[username]  = normIp;

    // Only create a new conversation if one doesn't already exist for this IP
    bool exists = false;
    for (const auto &conv : conversations) {
        if (conv.type == PrivateChat && conv.targetIp == normIp) {
            exists = true;
            break;
        }
    }
    if (!exists) {
        Conversation priv;
        priv.type     = PrivateChat;
        priv.name     = username;
        priv.targetIp = normIp;
        addConversation(priv);
    }
    updateUserStatus(normIp, true);
}

void MainWindow::onUserRemoved(const QString &ip)
{
    const QString normIp = normalizeIp(ip);
    updateUserStatus(normIp, false);
    knownUsers.remove(normIp);
}

void MainWindow::onMessageReceived(const QString &sender, const QString &routingId,
                                   const QString &content, const QString &type)
{
    if (sender == myUsername) return;
    const QString normId = (routingId == "TEAM") ? "TEAM" : normalizeIp(routingId);
    bool isCode = (type == "CODE");

    if (normId == "TEAM") {
        addMessageToConversation("team", sender, content, isCode);
    } else {
        // normId is the sender's IP
        if (!conversationItems.contains(normId)) {
            Conversation priv;
            priv.type     = PrivateChat;
            priv.name     = knownUsers.value(normId, sender);
            priv.targetIp = normId;
            addConversation(priv);
        }
        addMessageToConversation(normId, sender, content, isCode);
    }
}

void MainWindow::addMessageToConversation(const QString &identifier,
                                          const QString &sender,
                                          const QString &content,
                                          bool isCode)
{
    saveChatMessage(identifier, sender, content);
    if (!currentConversation) return;

    QString currentId = (currentConversation->type == TeamChat) ? "team" : currentConversation->targetIp;
    if (currentId == identifier) {
        bool showSender = (currentConversation->type == TeamChat);
        appendChatMessage(sender, content, isCode, false, showSender);
    } else {
        unreadCounts[identifier]++;
        showTrayNotification(sender, content);
    }
}

void MainWindow::onConnectionStatusChanged(const QString &ip, bool connected)
{
    updateUserStatus(normalizeIp(ip), connected);
    statusLabel->setText(connected ? "● Connected" : "● Disconnected");
}

// FIX: both senderIp values from FileServer go through normalizeIp before
//      being matched against conversationItems (which store plain IPv4).
void MainWindow::onFileTransferStarted(const QString &sender, const QString &senderIp,
                                       const QString &fileName, qint64 size)
{
    const QString normIp   = normalizeIp(senderIp);
    const QString identifier = conversationItems.contains(normIp) ? normIp : "team";

    // Keep username maps fresh
    if (!normIp.isEmpty() && !sender.isEmpty()) {
        knownUsers[normIp]    = sender;
        usernameToIp[sender]  = normIp;
    }

    saveChatMessage(identifier, sender, QString("[FILE] %1").arg(fileName));

    if (currentConversation) {
        QString currentId = (currentConversation->type == TeamChat)
                            ? "team" : currentConversation->targetIp;
        if (currentId == identifier)
            appendFileAttachment(fileName, size, false);
        else {
            unreadCounts[identifier]++;
            showTrayNotification("Incoming File",
                QString("%1 is sending you %2").arg(sender, fileName));
        }
    }
}

void MainWindow::onFileReceived(const QString &sender, const QString &senderIp,
                                const QString &fileName)
{
    const QString normIp     = normalizeIp(senderIp);
    const QString identifier = conversationItems.contains(normIp) ? normIp : "team";
    const QString msg        = QString("✅ File saved: %1").arg(fileName);

    saveChatMessage(identifier, "System", msg);

    if (currentConversation) {
        QString currentId = (currentConversation->type == TeamChat)
                            ? "team" : currentConversation->targetIp;
        if (currentId == identifier)
            appendChatMessage("System", msg, false, false, false);
    }

    showTrayNotification("File Received", QString("%1 · from %2").arg(fileName, sender));
    progressBar->setVisible(false);
}

void MainWindow::onFileTransferProgress(qint64 sent, qint64 total)
{
    progressBar->setVisible(true);
    progressBar->setMaximum(static_cast<int>(total));
    progressBar->setValue(static_cast<int>(sent));
}

void MainWindow::onFileTransferComplete()  { progressBar->setVisible(false); }

void MainWindow::onFileTransferError(const QString &e)
{
    QMessageBox::warning(this, "Transfer Error", e);
}

void MainWindow::onServerStarted(quint16 p)
{
    statusBar()->showMessage(QString("File server on port %1").arg(p), 3000);
}

void MainWindow::onServerStartFailed(const QString &r)
{
    QMessageBox::critical(this, "Server Error", r);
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
    bool ok;
    QString newName = QInputDialog::getText(this, "Change Username", "Enter new name:",
                                            QLineEdit::Normal, myUsername, &ok);
    if (!ok || newName.isEmpty()) return;

    myUsername = newName;
    QSettings settings("MarknStamp", "Share");
    settings.setValue("username", myUsername);
    netManager->setUsername(myUsername);
    fileClient->setUsername(myUsername);
    localUserLabel->setText(QString("You: %1").arg(myUsername));
}

void MainWindow::showTrayNotification(const QString &title, const QString &message)
{
    trayIcon->showMessage(title, message, QSystemTrayIcon::Information, 2000);
}
