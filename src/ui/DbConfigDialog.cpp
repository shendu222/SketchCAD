#include "core/I18n.h"
#include "DbConfigDialog.h"
#include "core/DrawingDb.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QComboBox>
#include <QStandardItemModel>
#include <QGroupBox>
#include <QCheckBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QFileDialog>
#include <QMessageBox>
#include <QDialogButtonBox>
#include <QTabWidget>
#include <QSqlDatabase>

namespace SketchCAD {

namespace {
void fillDriverCombo(QComboBox* combo) {
    combo->addItem(SketchCAD::I18n::t(QStringLiteral("SQLite（文件型，零配置）")), QStringLiteral("QSQLITE"));
    combo->addItem(SketchCAD::I18n::t(QStringLiteral("MySQL（服务器型）")), QStringLiteral("QMYSQL"));
    // 桌面 Qt 构建可能缺 QMYSQL 插件：禁用并提示（后端协同通道走 libmysql.dll 不受此影响）。
    if (!QSqlDatabase::isDriverAvailable(QStringLiteral("QMYSQL"))) {
        const int idx = combo->findData(QStringLiteral("QMYSQL"));
        if (auto* m = qobject_cast<QStandardItemModel*>(combo->model())) {
            if (QStandardItem* item = m->item(idx)) item->setEnabled(false);
        }
    }
}

}  // namespace

DbConnectionConfig DbConfigDialog::configFromForm(const Form& form, bool enabled) const {
    DbConnectionConfig c;
    c.driver = form.driver->currentData().toString();
    c.dbPath = form.path ? form.path->text().trimmed() : QString();
    c.host   = form.host->text().trimmed();
    c.port   = form.port->text().trimmed().toInt();
    if (c.port <= 0) c.port = 3306;
    c.dbName = form.dbName->text().trimmed();
    c.user   = form.user->text();
    c.pass   = form.pass->text();
    c.enabled = enabled;
    return c;
}

DbConfigDialog::DbConfigDialog(QWidget* parent)
    : QDialog(parent) {
    setWindowTitle(SketchCAD::I18n::t(tr("数据库配置")));
    setMinimumWidth(520);
    auto* mainLayout = new QVBoxLayout(this);

    auto* note = new QLabel(SketchCAD::I18n::t(tr(
        "此处统一管理【图纸存储】与【协同工作】两处数据库连接；保存后各模块同步生效。")), this);
    note->setWordWrap(true);
    mainLayout->addWidget(note);

    tabs_ = new QTabWidget(this);

    // ---- 页 1：图纸存储 ----
    auto* drawingPage = new QWidget(tabs_);
    auto* dl = new QVBoxLayout(drawingPage);
    drawing_.driver = new QComboBox(drawingPage);
    fillDriverCombo(drawing_.driver);
    connect(drawing_.driver, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &DbConfigDialog::onDrawingDriverChanged);
    dl->addWidget(new QLabel(SketchCAD::I18n::t(tr("数据库类型："))));
    dl->addWidget(drawing_.driver);

    drawing_.sqlite = new QGroupBox(SketchCAD::I18n::t(tr("SQLite 设置")), drawingPage);
    auto* sf = new QFormLayout(drawing_.sqlite);
    drawing_.path = new QLineEdit(drawing_.sqlite);
    drawing_.path->setPlaceholderText(SketchCAD::I18n::t(tr("留空则使用默认：~/SketchCAD/sketchcad_drawings.db")));
    auto* browseBtn = new QPushButton(SketchCAD::I18n::t(tr("浏览...")), drawing_.sqlite);
    connect(browseBtn, &QPushButton::clicked, this, &DbConfigDialog::onBrowse);
    auto* pathRow = new QHBoxLayout;
    pathRow->addWidget(drawing_.path);
    pathRow->addWidget(browseBtn);
    sf->addRow(SketchCAD::I18n::t(tr("数据库文件：")), pathRow);
    dl->addWidget(drawing_.sqlite);

    drawing_.mysql = new QGroupBox(SketchCAD::I18n::t(tr("MySQL 设置")), drawingPage);
    auto* mf = new QFormLayout(drawing_.mysql);
    drawing_.host = new QLineEdit(drawing_.mysql);
    drawing_.port = new QLineEdit(drawing_.mysql);
    drawing_.port->setFixedWidth(90);
    drawing_.dbName = new QLineEdit(drawing_.mysql);
    drawing_.user = new QLineEdit(drawing_.mysql);
    drawing_.pass = new QLineEdit(drawing_.mysql);
    drawing_.pass->setEchoMode(QLineEdit::Password);
    mf->addRow(SketchCAD::I18n::t(tr("主机：")), drawing_.host);
    mf->addRow(SketchCAD::I18n::t(tr("端口：")), drawing_.port);
    mf->addRow(SketchCAD::I18n::t(tr("数据库名：")), drawing_.dbName);
    mf->addRow(SketchCAD::I18n::t(tr("用户名：")), drawing_.user);
    mf->addRow(SketchCAD::I18n::t(tr("密码：")), drawing_.pass);
    dl->addWidget(drawing_.mysql);

    auto* testDrawingBtn = new QPushButton(SketchCAD::I18n::t(tr("测试图纸库连接")), drawingPage);
    connect(testDrawingBtn, &QPushButton::clicked, this, &DbConfigDialog::onTestDrawing);
    dl->addWidget(testDrawingBtn);
    tabs_->addTab(drawingPage, SketchCAD::I18n::t(tr("图纸存储数据库")));

    // ---- 页 2：协同工作 ----
    auto* collabPage = new QWidget(tabs_);
    auto* cl = new QVBoxLayout(collabPage);
    collabEnabled_ = new QCheckBox(SketchCAD::I18n::t(tr("启用协同工作数据库（认证/会话/版本/审计）")), collabPage);
    cl->addWidget(collabEnabled_);

    collab_.driver = new QComboBox(collabPage);
    collab_.driver->addItem(SketchCAD::I18n::t(tr("MySQL（服务器型）")), QStringLiteral("QMYSQL"));
    connect(collab_.driver, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &DbConfigDialog::onCollabDriverChanged);
    cl->addWidget(new QLabel(SketchCAD::I18n::t(tr("数据库类型："))));
    cl->addWidget(collab_.driver);

    collab_.mysql = new QGroupBox(SketchCAD::I18n::t(tr("协同数据库连接")), collabPage);
    auto* cf = new QFormLayout(collab_.mysql);
    collab_.host = new QLineEdit(collab_.mysql);
    collab_.port = new QLineEdit(collab_.mysql);
    collab_.port->setText(QStringLiteral("3306"));
    collab_.dbName = new QLineEdit(collab_.mysql);
    collab_.user = new QLineEdit(collab_.mysql);
    collab_.pass = new QLineEdit(collab_.mysql);
    collab_.pass->setEchoMode(QLineEdit::Password);
    cf->addRow(SketchCAD::I18n::t(tr("服务器地址：")), collab_.host);
    cf->addRow(SketchCAD::I18n::t(tr("端口：")), collab_.port);
    cf->addRow(SketchCAD::I18n::t(tr("数据库名：")), collab_.dbName);
    cf->addRow(SketchCAD::I18n::t(tr("用户名：")), collab_.user);
    cf->addRow(SketchCAD::I18n::t(tr("密码：")), collab_.pass);
    cl->addWidget(collab_.mysql);

    auto* testCollabBtn = new QPushButton(SketchCAD::I18n::t(tr("测试协同库连接")), collabPage);
    connect(testCollabBtn, &QPushButton::clicked, this, &DbConfigDialog::onTestCollab);
    cl->addWidget(testCollabBtn);
    tabs_->addTab(collabPage, SketchCAD::I18n::t(tr("协同工作数据库")));

    mainLayout->addWidget(tabs_);

    auto* btnBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(btnBox, &QDialogButtonBox::accepted, this, &DbConfigDialog::onAccepted);
    connect(btnBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    mainLayout->addWidget(btnBox);

    refresh();
}

void DbConfigDialog::refresh() {
    DbConfigManager* m = DbConfigManager::instance();
    m->load();  // 以磁盘最新状态为准，保证多模块一致
    const DbConnectionConfig& d = m->drawing();
    const DbConnectionConfig& c = m->collab();

    int idx = drawing_.driver->findData(d.driver);
    drawing_.driver->setCurrentIndex(idx < 0 ? 0 : idx);
    drawing_.path->setText(d.dbPath);
    drawing_.host->setText(d.host);
    drawing_.port->setText(QString::number(d.port));
    drawing_.dbName->setText(d.dbName);
    drawing_.user->setText(d.user);
    drawing_.pass->setText(d.pass);

    collabEnabled_->setChecked(c.enabled);
    int cidx = collab_.driver->findData(c.driver);
    collab_.driver->setCurrentIndex(cidx < 0 ? 0 : cidx);
    collab_.host->setText(c.host);
    collab_.port->setText(QString::number(c.port));
    collab_.dbName->setText(c.dbName);
    collab_.user->setText(c.user);
    collab_.pass->setText(c.pass);

    onDrawingDriverChanged(drawing_.driver->currentIndex());
    onCollabDriverChanged(collab_.driver->currentIndex());
}

void DbConfigDialog::onDrawingDriverChanged(int index) {
    const bool isSqlite = drawing_.driver->itemData(index).toString() == QStringLiteral("QSQLITE");
    drawing_.sqlite->setVisible(isSqlite);
    drawing_.mysql->setVisible(!isSqlite);
}

void DbConfigDialog::onCollabDriverChanged(int /*index*/) {
    // 协同库固定 MySQL，当前仅切换可见性占位（保留扩展）。
    collab_.mysql->setVisible(true);
}

void DbConfigDialog::onBrowse() {
    const QString cur = drawing_.path->text().isEmpty()
        ? QDir::homePath() : drawing_.path->text();
    const QString path = QFileDialog::getSaveFileName(this,
        SketchCAD::I18n::t(tr("选择 SQLite 数据库文件")), cur,
        SketchCAD::I18n::t(tr("SQLite 数据库 (*.db *.sqlite);;所有文件 (*.*)")));
    if (!path.isEmpty()) drawing_.path->setText(path);
}

void DbConfigDialog::onTestDrawing() {
    const QString driver = drawing_.driver->currentData().toString();
    if (!QSqlDatabase::isDriverAvailable(driver)) {
        QMessageBox::warning(this, SketchCAD::I18n::t(tr("测试连接")),
            SketchCAD::I18n::t(tr("当前 Qt 构建未包含该数据库驱动（%1）。")).arg(driver));
        return;
    }
    const QString err = DrawingDb::testConnection(driver, drawing_.path->text().trimmed(),
        drawing_.host->text().trimmed(), drawing_.port->text().toInt(),
        drawing_.dbName->text().trimmed(), drawing_.user->text(), drawing_.pass->text());
    if (err.isEmpty())
        QMessageBox::information(this, SketchCAD::I18n::t(tr("测试连接")),
                                 SketchCAD::I18n::t(tr("连接成功。")));
    else
        QMessageBox::warning(this, SketchCAD::I18n::t(tr("测试连接")),
                             SketchCAD::I18n::t(tr("连接失败：\n%1")).arg(err));
}

void DbConfigDialog::onTestCollab() {
    // 协同库后端走 libmysql.dll（不受 Qt QMYSQL 插件影响），用 DrawingDb::testConnection
    // 仅做静态连通性探测；若 Qt 插件缺失则给出说明，不阻塞保存。
    const QString host = collab_.host->text().trimmed();
    const QString err = DrawingDb::testConnection(QStringLiteral("QMYSQL"), QString(),
        host, collab_.port->text().toInt(), collab_.dbName->text().trimmed(),
        collab_.user->text(), collab_.pass->text());
    if (err.isEmpty())
        QMessageBox::information(this, SketchCAD::I18n::t(tr("测试连接")),
                                 SketchCAD::I18n::t(tr("协同库连接成功。")));
    else
        QMessageBox::warning(this, SketchCAD::I18n::t(tr("测试连接")),
            SketchCAD::I18n::t(tr("协同库连接失败：\n%1\n（若Qt缺少QMYSQL插件，请以后端日志为准）")).arg(err));
}

void DbConfigDialog::onAccepted() {
    DbConfigManager* m = DbConfigManager::instance();
    DbConnectionConfig d = configFromForm(drawing_, false);
    if (d.dbPath.isEmpty()) d.dbPath = DbConfigManager::defaultDrawingPath();
    m->setDrawing(d);
    m->setCollab(configFromForm(collab_, collabEnabled_->isChecked()));

    if (!m->save()) {
        QMessageBox::warning(this, SketchCAD::I18n::t(tr("数据库配置")),
            SketchCAD::I18n::t(tr("配置写入失败：%1")).arg(m->lastError()));
        return;
    }
    emit configApplied();
    // 兼容旧槽：图纸库参数（MainWindow 按需处理）
    emit configAccepted(d.driver, d.dbPath, d.host, d.dbName, d.user, d.pass, d.port);
    accept();
}

} // namespace SketchCAD
