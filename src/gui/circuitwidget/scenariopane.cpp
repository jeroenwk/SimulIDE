/***************************************************************************
 *   Scenarios pane (specs/scenarios.md)                                   *
 ***( see copyright.txt file at root folder )*******************************/

#include <functional>
#include <QVBoxLayout>
#include <QLineEdit>
#include <QHBoxLayout>
#include <QToolButton>
#include <QTreeWidget>
#include <QHeaderView>
#include <QLabel>
#include <QTimer>
#include <QMenu>
#include <QKeyEvent>
#include <QInputDialog>
#include <QMessageBox>
#include <QDialog>
#include <QFormLayout>
#include <QPlainTextEdit>
#include <QDialogButtonBox>
#include <QPushButton>

#include "scenariopane.h"
#include "scenarios.h"
#include "circuit.h"

enum { cActive=0, cName, cDesc, cCount };

ScenarioPane::ScenarioPane( QWidget* parent )
            : QWidget( parent )
{
    QVBoxLayout* lay = new QVBoxLayout( this );
    lay->setContentsMargins( 0, 0, 0, 0 );
    lay->setSpacing( 0 );

    QHBoxLayout* top = new QHBoxLayout();
    top->setContentsMargins( 6, 2, 4, 2 );
    top->setSpacing( 4 );
    auto button = [&]( QString text, QString tip, std::function<void()> f ){
        QToolButton* b = new QToolButton( this );
        b->setText( text );
        b->setToolTip( tip );
        b->setAutoRaise( true );
        b->setFocusPolicy( Qt::NoFocus );
        connect( b, &QToolButton::clicked, this, f );
        top->addWidget( b );
    };
    button( tr("+ Save current"), tr("Save the switches, sources, dials and disabled parts as a new scenario"), [this](){ saveNew(); } );
    button( tr("Apply"),  tr("Set the parts as the selected scenario has them (Enter)"), [this](){ applySelected(); } );
    button( tr("Edit…"), tr("Change the name and description of the selected scenario (Space)"), [this](){ editSelected(); } );
    button( tr("Update"), tr("Save the circuit's controls now into the selected scenario"), [this](){ updateSelected(); } );
    button( tr("Delete"), tr("Delete the selected scenario (Backspace)"), [this](){ deleteSelected(); } );
    top->addStretch( 1 );
    lay->addLayout( top );

    m_empty = new QLabel( tr("No scenarios yet. Set the switches, sources, dials and disabled parts for one "
                             "use of the circuit (e.g. mains input, or a bench stage), then + Save current."), this );
    m_empty->setWordWrap( true );
    m_empty->setAlignment( Qt::AlignTop | Qt::AlignLeft );
    m_empty->setContentsMargins( 8, 6, 8, 6 );
    lay->addWidget( m_empty );

    m_tree = new QTreeWidget( this );
    m_tree->setColumnCount( 4 );
    m_tree->setHeaderLabels( { "", tr("Scenario"), tr("Description"), tr("Settings") } );
    m_tree->setRootIsDecorated( false );
    m_tree->setUniformRowHeights( true );
    m_tree->setAlternatingRowColors( true );
    m_tree->setSelectionMode( QAbstractItemView::SingleSelection );
    m_tree->setEditTriggers( QAbstractItemView::NoEditTriggers );   // Name and description: the Edit dialog
    m_tree->setContextMenuPolicy( Qt::CustomContextMenu );
    m_tree->header()->setStretchLastSection( false );
    m_tree->header()->setSectionResizeMode( cActive, QHeaderView::ResizeToContents );
    m_tree->header()->setSectionResizeMode( cName, QHeaderView::ResizeToContents );
    m_tree->header()->setSectionResizeMode( cDesc, QHeaderView::Stretch );
    m_tree->header()->setSectionResizeMode( cCount, QHeaderView::ResizeToContents );
    m_tree->installEventFilter( this );
    lay->addWidget( m_tree, 1 );

    connect( m_tree, &QTreeWidget::itemDoubleClicked, this, [this]( QTreeWidgetItem* it, int )
    {
        m_tree->setCurrentItem( it );
        applySelected();
    });
    connect( m_tree, &QTreeWidget::customContextMenuRequested, this, &ScenarioPane::contextMenu );

    m_timer = new QTimer( this );       // The ● follows switches and dials changed by hand
    m_timer->setInterval( 500 );
    connect( m_timer, &QTimer::timeout, this, [this](){ if( isVisible() ) markActive(); } );
    m_timer->start();

    follow();
}

void ScenarioPane::follow()
{
    Scenarios* s = Scenarios::self();
    if( s == m_scen ){ fill(); return; }
    if( m_scen ) disconnect( m_scen, nullptr, this, nullptr );
    m_scen = s;
    if( m_scen ) connect( m_scen, &Scenarios::changed, this, [this](){ fill(); } );
    fill();
}

void ScenarioPane::fill()
{
    QString sel = selectedName();
    m_filling = true;
    m_tree->clear();
    int n = m_scen ? m_scen->list().size() : 0;
    for( int i=0; i<n; ++i )
    {
        const Scenario& s = m_scen->list().at( i );
        QTreeWidgetItem* it = new QTreeWidgetItem( m_tree );
        it->setText( cName, s.name );
        it->setData( cName, Qt::UserRole, s.name );
        QString first = s.desc.section('\n', 0, 0 );                     // A row shows the first line
        it->setText( cDesc, first+( s.desc.contains('\n') ? " …" : "" ) );
        it->setToolTip( cDesc, s.desc );
        it->setText( cCount, countText( s ) );
        if( s.name == sel ) m_tree->setCurrentItem( it );
    }
    m_filling = false;
    m_empty->setVisible( n == 0 );
    m_tree->setVisible( n > 0 );
    markActive();
}

// The row's Settings text and the hover text, also shown by the Edit dialog
QString ScenarioPane::countText( const Scenario& s )
{
    return QString::number( s.settings.size() )+( s.disabled.isEmpty() ? "" : tr(", %1 disabled").arg( s.disabled.size() ) );
}

QString ScenarioPane::tipText( const QStringList& diffs )
{
    return diffs.isEmpty() ? tr("The circuit is in this scenario now")
                           : tr("Applying it changes:")+"\n"+diffs.mid( 0, 20 ).join("\n")
                             +( diffs.size() > 20 ? "\n…" : "" );
}

void ScenarioPane::markActive()
{
    if( !m_scen ) return;
    m_filling = true;
    for( int i=0; i<m_tree->topLevelItemCount() && i<m_scen->list().size(); ++i )
    {
        QTreeWidgetItem* it = m_tree->topLevelItem( i );
        QStringList diffs = m_scen->differences( m_scen->list().at( i ) );
        it->setText( cActive, diffs.isEmpty() ? "●" : "" );
        QString tip = tipText( diffs );
        for( int c=0; c<4; ++c ) if( c != cDesc ) it->setToolTip( c, tip );
        QFont f = it->font( cName );
        f.setBold( diffs.isEmpty() );
        it->setFont( cName, f );
    }
    m_filling = false;
}

QString ScenarioPane::selectedName()
{
    QTreeWidgetItem* it = m_tree->currentItem();
    return it ? it->data( cName, Qt::UserRole ).toString() : QString();
}

// The name and description dialog of Save current and Edit: a one-line name, a multiline
// description. False when cancelled
bool ScenarioPane::editDialog( const QString& title, QString& name, QString& desc, const QString& current,
                               const Scenario& scen )
{
    QDialog dlg( window() );
    dlg.setWindowTitle( title );
    QFormLayout* form = new QFormLayout( &dlg );
    QLineEdit* nameEd = new QLineEdit( name, &dlg );
    QPlainTextEdit* descEd = new QPlainTextEdit( desc, &dlg );
    descEd->setTabChangesFocus( true );
    descEd->setMinimumSize( 460, 80 );
    descEd->setMaximumHeight( 120 );
    form->addRow( tr("Name:"), nameEd );
    form->addRow( tr("Description:"), descEd );

    // What it holds (the row's Settings column) and what applying it changes (the row's hover)
    QStringList diffs = m_scen->differences( scen );
    QString held = tr("%1 settings").arg( scen.settings.size() )
                 +( scen.disabled.isEmpty() ? "" : tr(", %1 disabled").arg( scen.disabled.size() ) );
    QString now = current.isEmpty() ? tr("as the circuit is now")
                : diffs.isEmpty()    ? tipText( diffs )
                : tr("applying it changes %1 (bold, first)").arg( diffs.size() == 1 ? tr("1 setting") : tr("%1 settings").arg( diffs.size() ) );
    QLabel* info = new QLabel( held+"  ·  "+now, &dlg );
    info->setWordWrap( true );
    form->addRow( tr("Settings:"), info );
    QTreeWidget* list = new QTreeWidget( &dlg );
    list->setColumnCount( 4 );
    list->setHeaderLabels({ tr("Part"), tr("Setting"), tr("Scenario"), tr("Now") });
    list->setRootIsDecorated( false );
    list->setUniformRowHeights( true );
    list->setAlternatingRowColors( true );
    list->setSelectionMode( QAbstractItemView::NoSelection );
    list->setFocusPolicy( Qt::NoFocus );
    list->setMinimumHeight( 260 );
    QList<QTreeWidgetItem*> changed;
    for( const Scenarios::Row& r : m_scen->rows( scen ) )
    {
        QTreeWidgetItem* it = new QTreeWidgetItem( list, { r.part, r.prop, r.value, r.value == r.now ? "" : r.now } );
        if( r.value != r.now )   // Applying changes it: bold, listed first
        {
            QFont f = it->font( 0 ); f.setBold( true );
            for( int c=0; c<4; ++c ) it->setFont( c, f );
            it->setToolTip( 3, tr("Now %1; applying sets %2").arg( r.now, r.value ) );
            changed << it;
        }
    }
    for( int i=changed.size()-1; i>=0; --i ) list->insertTopLevelItem( 0, list->takeTopLevelItem( list->indexOfTopLevelItem( changed.at( i ) ) ) );
    for( int c=0; c<4; ++c ) list->resizeColumnToContents( c );
    form->addRow( list );
    QDialogButtonBox* box = new QDialogButtonBox( QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg );
    form->addRow( box );
    connect( box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject );
    connect( box, &QDialogButtonBox::accepted, &dlg, [&](){
        QString n = nameEd->text().trimmed();
        if( n.isEmpty() ){ nameEd->setFocus(); return; }
        if( n != current && m_scen->indexOf( n ) >= 0
         && QMessageBox::question( &dlg, title, tr("A scenario %1 exists. Replace it?").arg( n ) ) != QMessageBox::Yes )
            return;
        dlg.accept();
    });
    nameEd->selectAll();
    nameEd->setFocus();
    bool ok = dlg.exec() == QDialog::Accepted;
    refocus();
    if( !ok ) return false;
    name = nameEd->text().trimmed();
    desc = descEd->toPlainText().trimmed();
    return true;
}

// After a dialog the keyboard comes back here, not to whatever macOS picks (the hidden code
// editor took Cmd+S and crashed, 2026-12-03)
void ScenarioPane::refocus()
{
    window()->activateWindow();
    m_tree->setFocus( Qt::OtherFocusReason );
}

void ScenarioPane::select( const QString& name )
{
    for( int i=0; i<m_tree->topLevelItemCount(); ++i )
        if( m_tree->topLevelItem( i )->data( cName, Qt::UserRole ).toString() == name )
            m_tree->setCurrentItem( m_tree->topLevelItem( i ) );
}

void ScenarioPane::saveNew()
{
    if( !m_scen ) return;
    QString base = tr("Scenario %1");
    int k = m_scen->list().size()+1;
    while( m_scen->indexOf( base.arg( k ) ) >= 0 ) k++;
    QString name = base.arg( k ), desc;
    if( !editDialog( tr("Save scenario"), name, desc, "", m_scen->capture( name, "" ) ) ) return;
    select( m_scen->save( name, desc ) );                     // A replace (confirmed) keeps its place
}

void ScenarioPane::editSelected()
{
    QString name = selectedName();
    if( !m_scen || name.isEmpty() ) return;
    QString n = name, desc = m_scen->list().at( m_scen->indexOf( name ) ).desc;
    if( !editDialog( tr("Edit scenario"), n, desc, name, m_scen->list().at( m_scen->indexOf( name ) ) ) ) return;
    if( n != name && m_scen->indexOf( n ) >= 0 ) m_scen->remove( n );   // Replace confirmed in the dialog
    m_scen->edit( name, n, desc );
    select( n );
}

void ScenarioPane::applySelected()
{
    QString name = selectedName();
    if( m_scen && !name.isEmpty() ) m_scen->apply( name );
    markActive();
}

void ScenarioPane::updateSelected()
{
    QString name = selectedName();
    if( !m_scen || name.isEmpty() ) return;
    bool yes = QMessageBox::question( this, tr("Update scenario"), tr("Save the controls now into scenario %1?").arg( name ) ) == QMessageBox::Yes;
    refocus();
    if( yes ) m_scen->save( name );
}

void ScenarioPane::deleteSelected()
{
    QString name = selectedName();
    if( !m_scen || name.isEmpty() ) return;
    bool yes = QMessageBox::question( this, tr("Delete scenario"), tr("Delete scenario %1?").arg( name ) ) == QMessageBox::Yes;
    refocus();
    if( yes ) m_scen->remove( name );
}

void ScenarioPane::contextMenu( const QPoint& pos )
{
    QTreeWidgetItem* it = m_tree->itemAt( pos );
    QMenu menu;
    if( it )
    {
        m_tree->setCurrentItem( it );
        QString name = selectedName();
        menu.addAction( tr("Apply"), [this](){ applySelected(); } );
        menu.addAction( tr("Update from the circuit now"), [this](){ updateSelected(); } );
        menu.addAction( tr("Edit…"), [this](){ editSelected(); } );
        menu.addSeparator();
        menu.addAction( tr("Move up"),   [this, name](){ m_scen->move( name, -1 ); } );
        menu.addAction( tr("Move down"), [this, name](){ m_scen->move( name,  1 ); } );
        menu.addSeparator();
        menu.addAction( tr("Delete"), [this](){ deleteSelected(); } );
    }
    else menu.addAction( tr("Save current as a scenario"), [this](){ saveNew(); } );
    menu.exec( m_tree->viewport()->mapToGlobal( pos ) );
}

bool ScenarioPane::eventFilter( QObject* obj, QEvent* ev )
{
    if( obj == m_tree && ev->type() == QEvent::KeyPress )
    {
        QKeyEvent* k = static_cast<QKeyEvent*>( ev );
        if( k->key() == Qt::Key_Return || k->key() == Qt::Key_Enter ){ applySelected(); return true; }
        if( k->key() == Qt::Key_Space && k->modifiers() == Qt::NoModifier ){ editSelected(); return true; }
        if( k->key() == Qt::Key_Backspace || k->key() == Qt::Key_Delete ){ deleteSelected(); return true; }
    }
    return QWidget::eventFilter( obj, ev );
}
