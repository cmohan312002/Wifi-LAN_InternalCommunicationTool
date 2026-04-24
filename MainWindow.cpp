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
#include <QSettings>
#include <QScrollBar>
#include <QInputDialog>
#include <QClipboard>
#include <QPainter>
#include <QPixmap>
#include <QTextCursor>
#include <QListWidgetItem>
#include <QEvent>
#include <QKeyEvent>

// ===========================================================================
MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , netManager(new NetworkManager(this))
    , fileServer(new FileServer(this))
    , fileClient(new FileClient(this))
    , trayIcon(new QSystemTrayIcon(this))
{
    QSettings s("MarknStamp", "Share");
    myUsername = s.value("username").toString();
    if (myUsername.isEmpty()) {
        myUsername = QString("User_%1").arg(QDateTime::currentMSecsSinceEpoch() % 10000);
        s.setValue("username", myUsername);
    }

    setupUi();
    applyStyles();
    setWindowTitle(QString("MarknStamp Share — %1").arg(myUsername));
    setMinimumSize(860, 580);

    fileClient->setUsername(myUsername);

    // Tray
    QPixmap px(64, 64);
    px.fill(Qt::transparent);
    QPainter p(&px);
    p.setBrush(QColor("#0052cc")); p.setPen(Qt::NoPen);
    p.drawEllipse(0, 0, 64, 64);
    p.setPen(Qt::white);
    p.setFont(QFont("Segoe UI", 26, QFont::Bold));
    p.drawText(px.rect(), Qt::AlignCenter, myUsername.left(2).toUpper());
    trayIcon->setIcon(QIcon(px));
    trayIcon->show();

    // ---- UI signals ----
    connect(sendButton,        &QPushButton::clicked, this, &MainWindow::sendChatMessage);
    connect(attachButton,      &QPushButton::clicked, this, &MainWindow::attachFile);
    connect(urlButton,         &QPushButton::clicked, this, &MainWindow::shareUrl);
    connect(codeButton,        &QPushButton::clicked, this, &MainWindow::sendCodeSnippet);
    connect(openFolderButton,  &QPushButton::clicked, this, &MainWindow::openReceivedFilesFolder);
    messageInput->installEventFilter(this);

    // ---- NetworkManager signals ----
    connect(netManager, &NetworkManager::userJoined,
            this, &MainWindow::onUserJoined);
    connect(netManager, &NetworkManager::userLeft,
            this, &MainWindow::onUserLeft);
    connect(netManager, &NetworkManager::peerConnected,
            this, &MainWindow::onPeerConnected);
    connect(netManager, &NetworkManager::peerDisconnected,
            this, &MainWindow::onPeerDisconnected);
    connect(netManager, &NetworkManager::messageReceived,
            this, &MainWindow::onMessageReceived);
    // File data from network goes to FileServer for reassembly
    // (Only needed if you route file bytes through NetworkManager;
    //  FileServer listens on its own TCP port so this is typically unused)

    // ---- FileServer signals ----
    connect(fileServer, &FileServer::fileTransferStarted,
            this, &MainWindow::onFileTransferStarted);
    connect(fileServer, &FileServer::fileReceived,
            this, &MainWindow::onFileReceived);
    connect(fileServer, &FileServer::serverStarted,
            this, &MainWindow::onServerStarted);
    connect(fileServer, &FileServer::serverStartFailed,
            this, &MainWindow::onServerStartFailed);
    connect(fileServer, &FileServer::receiveProgress,
            this, &MainWindow::onFileTransferProgress);

    // ---- FileClient signals ----
    connect(fileClient, &FileClient::transferProgress,
            this, &MainWindow::onTransferProgress);
    connect(fileClient, &FileClient::transferComplete,
            this, &MainWindow::onTransferComplete);
    connect(fileClient, &FileClient::errorOccurred,
            this, &MainWindow::onTransferError);

    netManager->setUsername(myUsername);
    fileServer->startServer(17117, 5);

    appendChatMessage("System",
        QString("Welcome, %1! Waiting for team members to connect…").arg(myUsername),
        false, false);
}

MainWindow::~MainWindow() { trayIcon->hide(); }

// ---------------------------------------------------------------------------
//  Enter = send,  Shift+Enter = newline
// ---------------------------------------------------------------------------
bool MainWindow::eventFilter(QObject *obj, QEvent *event)
{
    if (obj == messageInput && event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent*>(event);
        if (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
            if (ke->modifiers() & Qt::ShiftModifier) return false;
            sendChatMessage();
            return true;
        }
    }
    return QMainWindow::eventFilter(obj, event);
}

// ===========================================================================
//  UI Setup
// ===========================================================================
void MainWindow::setupUi()
{
    QWidget *central = new QWidget(this);
    setCentralWidget(central);
    QHBoxLayout *root = new QHBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // ===================== SIDEBAR =====================
    QWidget *sidebar = new QWidget();
    sidebar->setFixedWidth(230);
    sidebar->setObjectName("sidebar");
    QVBoxLayout *sl = new QVBoxLayout(sidebar);
    sl->setContentsMargins(12, 16, 12, 12);
    sl->setSpacing(6);

    QLabel *appName = new QLabel("MarknStamp Share");
    appName->setObjectName("appName");
    sl->addWidget(appName);

    // Own user chip
    QWidget *chip = new QWidget();
    chip->setObjectName("userChip");
    QHBoxLayout *cl = new QHBoxLayout(chip);
    cl->setContentsMargins(10, 7, 10, 7); cl->setSpacing(8);
    QLabel *av = new QLabel(myUsername.left(2).toUpper());
    av->setObjectName("userAvatar");
    cl->addWidget(av);
    QLabel *un = new QLabel(myUsername);
    un->setObjectName("userName"); un->setMaximumWidth(120);
    cl->addWidget(un, 1);
    QLabel *dot = new QLabel(); dot->setObjectName("statusDot");
    cl->addWidget(dot);
    sl->addWidget(chip);

    memberCountLabel = new QLabel("0 members online");
    memberCountLabel->setObjectName("sectionLabel");
    sl->addWidget(memberCountLabel);

    memberList = new QListWidget();
    memberList->setObjectName("memberList");
    memberList->setFrameShape(QFrame::NoFrame);
    memberList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    sl->addWidget(memberList, 1);

    QPushButton *changeBtn = new QPushButton("⚙ Change Username");
    changeBtn->setObjectName("toolBtn");
    connect(changeBtn, &QPushButton::clicked, this, &MainWindow::changeUsername);
    sl->addWidget(changeBtn);

    root->addWidget(sidebar);

    // ===================== CHAT AREA =====================
    QWidget *chat = new QWidget();
    chat->setObjectName("chatArea");
    QVBoxLayout *chatL = new QVBoxLayout(chat);
    chatL->setContentsMargins(0, 0, 0, 0);
    chatL->setSpacing(0);

    // Header
    QWidget *hdr = new QWidget();
    hdr->setObjectName("chatHeader"); hdr->setFixedHeight(58);
    QHBoxLayout *hl = new QHBoxLayout(hdr);
    hl->setContentsMargins(20, 0, 20, 0);
    QLabel *hAv = new QLabel("#"); hAv->setObjectName("headerAvatar");
    hl->addWidget(hAv);
    QVBoxLayout *hi = new QVBoxLayout(); hi->setSpacing(1);
    chatTitle = new QLabel("Team Chat"); chatTitle->setObjectName("chatTitle");
    QLabel *hSub = new QLabel("Everyone on the LAN"); hSub->setObjectName("chatSubtitle2");
    hi->addWidget(chatTitle); hi->addWidget(hSub);
    hl->addLayout(hi, 1);
    chatL->addWidget(hdr);

    // Chat display
    chatDisplay = new QTextEdit();
    chatDisplay->setObjectName("chatDisplay");
    chatDisplay->setReadOnly(true);
    chatDisplay->setFrameShape(QFrame::NoFrame);
    QPalette pal = chatDisplay->palette();
    pal.setColor(QPalette::Highlight,      QColor("#d0e8ff"));
    pal.setColor(QPalette::HighlightedText, QColor("#172b4d"));
    chatDisplay->setPalette(pal);
    chatL->addWidget(chatDisplay, 1);

    // Input area
    QWidget *inputArea = new QWidget();
    inputArea->setObjectName("inputArea");
    QVBoxLayout *il = new QVBoxLayout(inputArea);
    il->setContentsMargins(16, 10, 16, 14); il->setSpacing(8);

    QHBoxLayout *toolbar = new QHBoxLayout(); toolbar->setSpacing(6);
    attachButton     = new QPushButton("📎 Attach");  attachButton->setObjectName("toolBtn");
    urlButton        = new QPushButton("🔗 Link");     urlButton->setObjectName("toolBtn");
    codeButton       = new QPushButton("</> Code");    codeButton->setObjectName("toolBtn");
    openFolderButton = new QPushButton("📂 Files");    openFolderButton->setObjectName("toolBtn");
    toolbar->addWidget(attachButton);
    toolbar->addWidget(urlButton);
    toolbar->addWidget(codeButton);
    toolbar->addWidget(openFolderButton);
    toolbar->addStretch();
    QLabel *hint = new QLabel("Enter · send   Shift+Enter · newline");
    hint->setObjectName("inputHint"); toolbar->addWidget(hint);
    il->addLayout(toolbar);

    QHBoxLayout *inputRow = new QHBoxLayout(); inputRow->setSpacing(8);
    messageInput = new QTextEdit();
    messageInput->setObjectName("messageInput");
    messageInput->setPlaceholderText("Message the team...");
    messageInput->setFixedHeight(42);
    inputRow->addWidget(messageInput, 1);
    sendButton = new QPushButton("Send");
    sendButton->setObjectName("sendButton");
    sendButton->setFixedSize(68, 38);
    inputRow->addWidget(sendButton);
    il->addLayout(inputRow);
    chatL->addWidget(inputArea);
    root->addWidget(chat, 1);

    // Status bar
    statusBar()->setObjectName("statusBar");
    statusLabel = new QLabel("● Ready");
    progressBar = new QProgressBar();
    progressBar->setVisible(false);
    progressBar->setMaximumWidth(150);
    statusBar()->addPermanentWidget(statusLabel);
    statusBar()->addPermanentWidget(progressBar);

    // Menu
    QMenu *fm = menuBar()->addMenu("&File");
    connect(fm->addAction("Open Received Files Folder"), &QAction::triggered,
            this, &MainWindow::openReceivedFilesFolder);
    fm->addSeparator();
    connect(fm->addAction("Exit"), &QAction::triggered, this, &QMainWindow::close);
    QMenu *sm = menuBar()->addMenu("&Settings");
    connect(sm->addAction("Change Username..."), &QAction::triggered,
            this, &MainWindow::changeUsername);
}

void MainWindow::applyStyles()
{
    setStyleSheet(R"(
        * { font-family: "Segoe UI", "Arial", sans-serif; font-size: 11pt; color: #202124; }
        #sidebar       { background: #f4f5f7; border-right: 1px solid #dde1e7; }
        #appName       { font-size: 14pt; font-weight: 700; color: #0052cc; padding: 0 4px 6px; }
        #userChip      { background: #ffffff; border: 1px solid #dde1e7; border-radius: 10px; }
        #userAvatar    { background: #0052cc; color: white; font-weight: 700; border-radius: 18px;
                         padding: 5px; min-width: 30px; max-width: 30px;
                         min-height: 30px; max-height: 30px; qproperty-alignment: AlignCenter; }
        #userName      { font-size: 11pt; font-weight: 600; color: #172b4d; }
        #statusDot     { background: #36b37e; border-radius: 4px;
                         min-width: 8px; max-width: 8px; min-height: 8px; max-height: 8px; }
        #sectionLabel  { font-size: 9pt; font-weight: 700; color: #7a869a;
                         letter-spacing: 0.6px; padding: 10px 4px 4px; }
        #memberList    { background: transparent; border: none; font-size: 10pt; }
        #memberList::item { padding: 5px 8px; border-radius: 6px; }
        #memberList::item:hover { background: rgba(0,82,204,0.07); }
        #chatArea      { background: #ffffff; }
        #chatHeader    { background: #ffffff; border-bottom: 1px solid #dde1e7; }
        #headerAvatar  { background: #403294; color: white; font-weight: 700; border-radius: 8px;
                         padding: 8px; min-width: 36px; max-width: 36px;
                         min-height: 36px; max-height: 36px; font-size: 16pt;
                         qproperty-alignment: AlignCenter; }
        #chatTitle     { font-size: 14pt; font-weight: 700; color: #172b4d; }
        #chatSubtitle2 { font-size: 10pt; color: #7a869a; }
        #chatDisplay   { background: #ffffff; border: none; padding: 16px 20px; }
        #inputArea     { background: #ffffff; border-top: 1px solid #dde1e7; }
        #toolBtn       { background: transparent; border: 1px solid #c1c7d0; border-radius: 6px;
                         padding: 4px 10px; color: #42526e; font-size: 10pt; }
        #toolBtn:hover { background: #f4f5f7; border-color: #0052cc; color: #0052cc; }
        #messageInput  { background: #f4f5f7; border: 1.5px solid #dde1e7;
                         border-radius: 10px; padding: 8px 12px; font-size: 11pt; }
        #messageInput:focus { border-color: #0052cc; background: #ffffff; }
        #sendButton    { background: #0052cc; color: white; border: none;
                         border-radius: 8px; font-size: 11pt; font-weight: 600; }
        #sendButton:hover   { background: #0065ff; }
        #sendButton:pressed { background: #003fa3; }
        #inputHint     { font-size: 9pt; color: #97a0af; }
        QStatusBar     { background: #f4f5f7; border-top: 1px solid #dde1e7;
                         font-size: 10pt; color: #7a869a; }
    )");
}

// ===========================================================================
//  Message display
// ===========================================================================
void MainWindow::appendChatMessage(const QString &sender, const QString &msg,
                                   bool isCode, bool isSelf)
{
    const QString time = QDateTime::currentDateTime().toString("h:mm AP");

    QString bubble;
    if (isCode) {
        bubble = QString(
            "<div style='background:#1e1e2e;color:#cdd6f4;"
            "font-family:Consolas,\"Courier New\",monospace;font-size:10pt;"
            "padding:12px 14px;border-radius:8px;"
            "border-left:3px solid #0052cc;white-space:pre-wrap;'>%1</div>"
        ).arg(msg.toHtmlEscaped());
    } else if (isSelf) {
        bubble = QString(
            "<div style='background:#0052cc;color:#ffffff;"
            "padding:9px 14px;border-radius:16px 4px 16px 16px;"
            "font-size:11pt;line-height:1.45;display:inline-block;'>%1</div>"
        ).arg(msg.toHtmlEscaped());
    } else {
        QString bg = (sender == "System") ? "#fff3cd" : "#f0f2f5";
        QString fg = (sender == "System") ? "#856404" : "#172b4d";
        bubble = QString(
            "<div style='background:%1;color:%2;"
            "padding:9px 14px;border-radius:4px 16px 16px 16px;"
            "font-size:11pt;line-height:1.45;display:inline-block;'>%3</div>"
        ).arg(bg, fg, msg.toHtmlEscaped());
    }

    QString header;
    if (!isSelf) {
        QString nameColor = (sender == "System") ? "#856404" : "#172b4d";
        header = QString(
            "<div style='margin-bottom:2px;'>"
            "<span style='font-weight:600;color:%1;font-size:10pt;'>%2</span>"
            "<span style='color:#97a0af;font-size:9pt;margin-left:8px;'>%3</span>"
            "</div>"
        ).arg(nameColor, sender.toHtmlEscaped(), time);
    }

    QString html;
    if (isSelf) {
        html = QString(
            "<table width='100%%' cellpadding='0' cellspacing='0'>"
            "<tr><td width='25%%'></td>"
            "<td width='75%%' align='right' style='padding:3px 4px;'>"
            "%1<div style='font-size:9pt;color:#97a0af;margin-top:2px;text-align:right;'>%2</div>"
            "</td></tr></table>"
        ).arg(bubble, time);
    } else {
        html = QString(
            "<table width='100%%' cellpadding='0' cellspacing='0'>"
            "<tr><td width='75%%' align='left' style='padding:3px 4px;'>%1%2</td>"
            "<td width='25%%'></td></tr></table>"
        ).arg(header, bubble);
    }

    QTextCursor cur = chatDisplay->textCursor();
    cur.movePosition(QTextCursor::End);
    cur.insertHtml(html + "<br/>");
    scrollToBottom();
}

void MainWindow::appendFileCard(const QString &fileName, qint64 size, bool isSelf)
{
    const QString time    = QDateTime::currentDateTime().toString("h:mm AP");
    const QString sizeStr = size > 1024*1024
        ? QString::number(size/(1024.0*1024.0),'f',1)+" MB"
        : QString::number(size/1024.0,'f',1)+" KB";

    const QString card = QString(
        "<table cellpadding='0' cellspacing='0' style='"
        "background:%1;border:1px solid %2;border-radius:10px;padding:10px;'>"
        "<tr valign='middle'>"
        "<td style='background:#fff8ec;border-radius:8px;padding:8px;"
        "font-size:18pt;color:#de7921;width:40px;text-align:center;'>📄</td>"
        "<td style='padding-left:10px;'>"
        "<div style='font-weight:600;font-size:11pt;color:#172b4d;'>%3</div>"
        "<div style='font-size:9pt;color:#97a0af;margin-top:2px;'>%4</div>"
        "</td></tr></table>"
    ).arg(isSelf?"#e8f0fe":"#f4f5f7", isSelf?"#b3cbf7":"#dde1e7",
          fileName.toHtmlEscaped(), sizeStr);

    const QString timeDiv = QString(
        "<div style='font-size:9pt;color:#97a0af;margin-top:3px;%1'>%2</div>")
        .arg(isSelf?"text-align:right;":"", time);

    QString html;
    if (isSelf)
        html = QString("<table width='100%%' cellpadding='0' cellspacing='0'>"
                       "<tr><td width='15%%'></td>"
                       "<td width='85%%' align='right' style='padding:3px 4px;'>%1%2</td>"
                       "</tr></table>").arg(card, timeDiv);
    else
        html = QString("<table width='100%%' cellpadding='0' cellspacing='0'>"
                       "<tr><td width='85%%' style='padding:3px 4px;'>%1%2</td>"
                       "<td width='15%%'></td></tr></table>").arg(card, timeDiv);

    QTextCursor cur = chatDisplay->textCursor();
    cur.movePosition(QTextCursor::End);
    cur.insertHtml(html + "<br/>");
    scrollToBottom();
}

void MainWindow::appendUrlCard(const QString &url, bool isSelf)
{
    const QString time = QDateTime::currentDateTime().toString("h:mm AP");
    const QString card = QString(
        "<table cellpadding='0' cellspacing='0' style='"
        "background:#e8f4ff;border:1px solid #b3d9f7;border-radius:10px;padding:10px;'>"
        "<tr valign='middle'>"
        "<td style='background:#d0eaff;border-radius:8px;padding:8px;"
        "font-size:18pt;color:#0052cc;width:40px;text-align:center;'>🔗</td>"
        "<td style='padding-left:10px;'>"
        "<div style='font-size:11pt;'>"
        "<a href='%1' style='color:#0052cc;text-decoration:none;font-weight:500;'>%1</a>"
        "</div></td></tr></table>"
    ).arg(url.toHtmlEscaped());

    const QString timeDiv = QString(
        "<div style='font-size:9pt;color:#97a0af;margin-top:3px;%1'>%2</div>")
        .arg(isSelf?"text-align:right;":"", time);

    QString html;
    if (isSelf)
        html = QString("<table width='100%%' cellpadding='0' cellspacing='0'>"
                       "<tr><td width='15%%'></td>"
                       "<td width='85%%' align='right' style='padding:3px 4px;'>%1%2</td>"
                       "</tr></table>").arg(card, timeDiv);
    else
        html = QString("<table width='100%%' cellpadding='0' cellspacing='0'>"
                       "<tr><td width='85%%' style='padding:3px 4px;'>%1%2</td>"
                       "<td width='15%%'></td></tr></table>").arg(card, timeDiv);

    QTextCursor cur = chatDisplay->textCursor();
    cur.movePosition(QTextCursor::End);
    cur.insertHtml(html + "<br/>");
    scrollToBottom();
}

void MainWindow::scrollToBottom()
{
    QScrollBar *sb = chatDisplay->verticalScrollBar();
    sb->setValue(sb->maximum());
}

// ===========================================================================
//  Network slots
// ===========================================================================
void MainWindow::onUserJoined(const QString &username, const QString &ip)
{
    // Track in members map (ip -> name)
    members[ip]  = username;
    tcpReady[ip] = false;  // TCP not yet confirmed connected
    refreshMemberList();
    appendChatMessage("System",
        QString("%1 joined the team").arg(username), false, false);
    showTray("User joined", username + " is now online");
}

void MainWindow::onUserLeft(const QString &ip)
{
    QString username = members.value(ip, ip);
    members.remove(ip);
    tcpReady.remove(ip);
    refreshMemberList();
    appendChatMessage("System",
        QString("%1 left the team").arg(username), false, false);
}

void MainWindow::onPeerConnected(const QString &ip)
{
    tcpReady[ip] = true;
    QString name = members.value(ip, ip);
    qDebug() << "TCP peer ready:" << name << "@" << ip;
    statusLabel->setText(QString("● Connected to %1").arg(name));
    refreshMemberList();
}

void MainWindow::onPeerDisconnected(const QString &ip)
{
    tcpReady[ip] = false;
    refreshMemberList();
}

void MainWindow::onMessageReceived(const QString &sender, const QString &content,
                                   const QString &type)
{
    if (sender == myUsername) return;
    bool isCode = (type == "CODE");
    if (content.startsWith("[URL] "))
        appendUrlCard(content.mid(6), false);
    else
        appendChatMessage(sender, content, isCode, false);
    showTray(sender, content.left(80));
}

void MainWindow::refreshMemberList()
{
    memberList->clear();
    for (auto it = members.begin(); it != members.end(); ++it) {
        QString ip = it.key();
        QString name = it.value();
        bool ready = tcpReady.value(ip, false);
        QListWidgetItem *item = new QListWidgetItem(
            QString("%1 %2").arg(ready ? "●" : "○", name));
        item->setData(Qt::UserRole, ip);
        item->setForeground(ready ? QColor("#172b4d") : QColor("#7a869a"));
        memberList->addItem(item);
    }
    updateMemberCount();
}

void MainWindow::updateMemberCount()
{
    int n = members.size();
    memberCountLabel->setText(
        QString("%1 member%2 online").arg(n).arg(n==1?"":"s"));
}

// ===========================================================================
//  UI Actions
// ===========================================================================
void MainWindow::sendChatMessage()
{
    QString msg = messageInput->toPlainText().trimmed();
    if (msg.isEmpty()) return;

    QStringList connected = netManager->connectedPeerIps();
    if (connected.isEmpty()) {
        appendChatMessage("System", "No peers connected yet. Your message was not sent.", false, false);
        return;
    }

    netManager->sendToAll(msg, "MSG");
    appendChatMessage("You", msg, false, true);
    messageInput->clear();
    messageInput->setFixedHeight(42);
}

void MainWindow::attachFile()
{
    QStringList files = QFileDialog::getOpenFileNames(this, "Select Files to Share");
    if (files.isEmpty()) return;

    // Use connectedPeerIps() — guaranteed to be in ConnectedState
    QStringList peers = netManager->connectedPeerIps();
    if (peers.isEmpty()) {
        QMessageBox::warning(this, "No Peers", "No peers connected to send files to.");
        return;
    }

    for (const QString &path : files) {
        QFileInfo fi(path);
        for (const QString &ip : peers)
            fileClient->sendFile(ip, path);
        appendFileCard(fi.fileName(), fi.size(), true);
    }
}

void MainWindow::shareUrl()
{
    QString url = QApplication::clipboard()->text().trimmed();
    if (!url.startsWith("http"))
        url = QInputDialog::getText(this, "Share URL", "Enter URL to share:");
    if (url.isEmpty()) return;

    netManager->sendToAll(QString("[URL] %1").arg(url), "MSG");
    appendUrlCard(url, true);
}

void MainWindow::sendCodeSnippet()
{
    QString code = messageInput->toPlainText().trimmed();
    if (code.isEmpty())
        code = QInputDialog::getMultiLineText(this, "Code Snippet", "Paste your code:");
    if (code.isEmpty()) return;

    netManager->sendToAll(code, "CODE");
    appendChatMessage("You", code, true, true);
    messageInput->clear();
    messageInput->setFixedHeight(42);
}

void MainWindow::openReceivedFilesFolder()
{
    QString path = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
                 + "/MarknStamp_Share";
    QDir().mkpath(path);
    QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

void MainWindow::changeUsername()
{
    bool ok;
    QString name = QInputDialog::getText(this, "Change Username",
                                         "New username:", QLineEdit::Normal, myUsername, &ok);
    if (!ok || name.trimmed().isEmpty()) return;
    myUsername = name.trimmed();
    QSettings s("MarknStamp", "Share");
    s.setValue("username", myUsername);
    netManager->setUsername(myUsername);
    fileClient->setUsername(myUsername);
    setWindowTitle(QString("MarknStamp Share — %1").arg(myUsername));
}

// ===========================================================================
//  FileServer slots
// ===========================================================================
void MainWindow::onFileTransferStarted(const QString &sender, const QString &senderIp,
                                       const QString &fileName, qint64 size)
{
    Q_UNUSED(senderIp);
    appendFileCard(fileName, size, false);
    showTray("Incoming file", QString("%1 is sending %2").arg(sender, fileName));
    progressBar->setVisible(true);
    progressBar->setValue(0);
}

void MainWindow::onFileReceived(const QString &sender, const QString &senderIp,
                                const QString &fileName)
{
    Q_UNUSED(senderIp);
    appendChatMessage("System",
        QString("✅ %1 received from %2").arg(fileName, sender), false, false);
    progressBar->setVisible(false);
    showTray("File received", fileName);
}

void MainWindow::onFileTransferProgress(qint64 received, qint64 total)
{
    progressBar->setVisible(true);
    progressBar->setMaximum(static_cast<int>(total));
    progressBar->setValue(static_cast<int>(received));
}

void MainWindow::onServerStarted(quint16 port)
{
    statusBar()->showMessage(QString("File server ready on port %1").arg(port), 4000);
}

void MainWindow::onServerStartFailed(const QString &reason)
{
    QMessageBox::critical(this, "File Server Error", reason);
}

// ===========================================================================
//  FileClient slots
// ===========================================================================
void MainWindow::onTransferProgress(qint64 sent, qint64 total)
{
    progressBar->setVisible(true);
    progressBar->setMaximum(static_cast<int>(total));
    progressBar->setValue(static_cast<int>(sent));
}

void MainWindow::onTransferComplete()
{
    progressBar->setVisible(false);
    statusLabel->setText("● File sent");
}

void MainWindow::onTransferError(const QString &error)
{
    QMessageBox::warning(this, "Transfer Error", error);
    progressBar->setVisible(false);
}

// ===========================================================================
void MainWindow::showTray(const QString &title, const QString &msg)
{
    if (!isActiveWindow())
        trayIcon->showMessage(title, msg, QSystemTrayIcon::Information, 2500);
}
