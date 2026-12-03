/***************************************************************************
 *   Copyright (C) 2010 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QMimeData>
#include <QFileDialog>
#include <QSettings>
#include <QGuiApplication>
#include <QNativeGestureEvent>
#include <QScrollBar>
#include <QDebug>
#include <QApplication>
#include <QLineEdit>
#include <QTextEdit>
#include <QPlainTextEdit>
#include <QAbstractSpinBox>
#include <QComboBox>

#include "circuitview.h"
#include "inspector.h"
#include "simulator.h"
#include "keytext.h"
#include "exportdialog.h"
#include "circuitwidget.h"
#include "circuit.h"
#include "mainwindow.h"
#include "component.h"
#include "subcircuit.h"
#include "utils.h"
#include "e-diode.h"
#include "e-jfet.h"
#include "e-currreg.h"
#include "e-bjt.h"
#include "e-mosfet.h"
#include "linker.h"
#include "keyboardcontroller.h"
#include "pin.h"
#include <QGraphicsProxyWidget>

#define tr(str) QCoreApplication::translate("CircuitView",str)

CircuitView*  CircuitView::m_pSelf = NULL;

CircuitView::CircuitView( QWidget *parent )
           : QGraphicsView( parent )
{
    setObjectName( "CircuitView" );
    m_pSelf = this;

    m_scale = 1;
    m_help = "";
    m_circuit   = NULL;
    m_enterItem = NULL;
    m_kbdPressEmpty = false;

    eDiode::getModels();
    eJfet::getModels();
    eCurrReg::getModels();
    eBJT::getModels();
    eMosfet::getModels();

    //viewport()->setFixedSize( 3200, 2400 );
    bool scrollBars = MainWindow::self()->settings()->value( "Circuit/showScroll" ).toBool();
    setShowScroll( scrollBars );

    //setViewportUpdateMode( QGraphicsView::FullViewportUpdate );
    //setCacheMode( CacheBackground );
    //setRenderHint( QPainter::Antialiasing );
    setRenderHints( QPainter::HighQualityAntialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
    setTransformationAnchor( AnchorUnderMouse );
    setResizeAnchor( AnchorUnderMouse );
    setDragMode( RubberBandDrag );

    setAcceptDrops(true);
}
CircuitView::~CircuitView() { }

void CircuitView::clear()
{
    if( m_circuit ){
        m_circuit->clearCircuit();
        m_circuit->deleteLater();
    }
    m_circuit = new Circuit( -1600, -1200, 3200, 2400, this );
    setScene( m_circuit );
    // No touch events: on a Mac trackpad a finger resting over the canvas is a touch, and Qt
    // gives the focus on a touch as on a click, so the canvas took the simulation keys while
    // the mouse only moved over it. Pinch zoom and scrolling come as gesture and wheel events
    setAttribute( Qt::WA_AcceptTouchEvents, false );
    viewport()->setAttribute( Qt::WA_AcceptTouchEvents, false );
    resetMatrix();
    m_scale = 1;
    m_enterItem = NULL;
    centerOn( 0, 0 );
    KeyboardController::self()->reset();
}

void CircuitView::setShowScroll( bool show )
{
    m_showScroll = show;
    if( show ){
        setHorizontalScrollBarPolicy( Qt::ScrollBarAlwaysOn );
        setVerticalScrollBarPolicy( Qt::ScrollBarAlwaysOn );
        MainWindow::self()->settings()->setValue( "Circuit/showScroll", "true" );
    }else{
        setHorizontalScrollBarPolicy( Qt::ScrollBarAlwaysOff );
        setVerticalScrollBarPolicy( Qt::ScrollBarAlwaysOff );
        MainWindow::self()->settings()->setValue( "Circuit/showScroll", "false" );
}   }

void CircuitView::wheelEvent( QWheelEvent* event )
{
    // Trackpad two-finger scroll (pixel deltas, scroll phases): pan the canvas in the
    // direction of the gesture. Mouse wheel, or Cmd/Ctrl + scroll: zoom, as before
    bool trackpad = !event->pixelDelta().isNull() || event->phase() != Qt::NoScrollPhase;
    bool zoomKey  = event->modifiers() & Qt::ControlModifier;

    if( trackpad && !zoomKey )
    {
        QPoint d = event->pixelDelta();
        if( d.isNull() ) d = event->angleDelta()/8;
        horizontalScrollBar()->setValue( horizontalScrollBar()->value() - d.x() );
        verticalScrollBar()->setValue(   verticalScrollBar()->value()   - d.y() );
        event->accept();
        return;
    }
    QPoint a = event->angleDelta();
    int delta = a.y() ? a.y() : a.x();
    if( trackpad && !event->pixelDelta().isNull() ) delta = event->pixelDelta().y()*4;
    zoomAtMouse( pow( 2.0, delta / 700.0 ) );
    event->accept();
}

void CircuitView::zoomAtMouse( qreal f )
{
    if( f <= 0 ) return;
    scale( f, f );
    m_scale *= f;
}

bool CircuitView::viewportEvent( QEvent* event )
{
    if( event->type() == QEvent::NativeGesture )  // Trackpad pinch: zoom
    {
        QNativeGestureEvent* g = static_cast<QNativeGestureEvent*>( event );
        if( g->gestureType() == Qt::ZoomNativeGesture )
        {
            zoomAtMouse( 1.0 + g->value() );
            return true;
        }
        if( g->gestureType() == Qt::SmartZoomNativeGesture )  // Two-finger double tap
        {
            zoomToFit();
            return true;
    }   }
    return QGraphicsView::viewportEvent( event );
}

void CircuitView::dragEnterEvent( QDragEnterEvent* event )
{
    event->accept();
    m_enterItem = NULL;

    QString type = event->mimeData()->html();
    QString name = event->mimeData()->text();

    if( type.isEmpty() || name.isEmpty() ) return;

    m_enterItem = m_circuit->createItem( type, name+"-"+m_circuit->newSceneId() );
    if( m_enterItem )
    {
        if( type == "Subcircuit" )
        {
            SubCircuit* subC = static_cast<SubCircuit*>( m_enterItem );
            if( !subC->isBoard() ) subC->setLogicSymbol( true );
        }
        m_circuit->clearSelection();
        m_circuit->addComponent( m_enterItem );
        m_circuit->saveCompChange( m_enterItem->getUid(), COMP_STATE_NEW, "" );

        m_enterItem->setPos( mapToScene( event->pos() ) );
        m_enterItem->setSelected( true );

        this->setFocus();
    }
}

void CircuitView::dragMoveEvent( QDragMoveEvent* event )
{
    event->accept();
    if( m_enterItem ) m_enterItem->moveTo( toGrid( mapToScene( event->pos() ) ) );
}

void CircuitView::dragLeaveEvent( QDragLeaveEvent* event )
{
    event->accept();
    if( !m_enterItem ) return;

    m_circuit->removeComp( m_enterItem );
    Circuit::self()->removeLastUndo();
    m_enterItem = NULL;
}

void CircuitView::mousePressEvent( QMouseEvent* event )
{
    m_waitForDragStart = false;
    // Cmd+click (no Shift) keeps network mode: on a wire it marks it; a right click too:
    // a wire's Colours… takes the marked wires (specs/wire-colors.md)
    KeyboardController::self()->mousePressed( ( event->button() == Qt::LeftButton
                                             && event->modifiers() == Qt::ControlModifier )
                                           || event->button() == Qt::RightButton );
    KeyboardController::self()->pressedAt( mapToScene( event->pos() ) );
    m_kbdPressPos   = event->pos();
    m_circuit->stopFlash();                             // The mouse is in charge now (specs/parts-pane.md)
    m_kbdPressEmpty = event->button() == Qt::LeftButton && event->modifiers() == Qt::NoModifier
                   && !hitItem( event->pos() ) && !m_circuit->is_constarted();

    if( event->button() == Qt::LeftButton && event->modifiers() == Qt::NoModifier
     && !m_circuit->is_constarted() && KeyboardController::self()->handlePress( event->pos() ) )
    {                                                   // A corner handle of the selected shape
        event->accept();                                // (specs/gfx-arrange.md): it is dragged
        m_kbdPressEmpty = false;
        setFocus( Qt::MouseFocusReason );
        return;
    }

    if( event->button()   == Qt::LeftButton
     && event->modifiers() & Qt::ControlModifier
     && event->modifiers() & Qt::ShiftModifier
     && !m_circuit->is_constarted() )                   // Prepare Copy by drag
    {
        QGraphicsItem* item = hitItem( event->pos() );   // Not a locked part
        if( item ){                                                 // Check if item exists before start drag:
            while ( item->parentItem() ) item = item->parentItem(); // Make sure the item deselected is the top graphic item.

            if( !item->isSelected() ) m_circuit->clearSelection();  // If the comp is not selected when drag starts, clear all the selections.
            else                      item->setSelected( false );
            m_mousePressPos = event->pos();
            m_waitForDragStart = true;
        }
    }
    else if( event->button() == Qt::MidButton )
    {
        event->accept();
        setDragMode( QGraphicsView::ScrollHandDrag );

        QGraphicsView::mousePressEvent( event );
        if( event->isAccepted() ) return;

        event = new QMouseEvent( QEvent::MouseButtonPress, event->pos(),
                                 Qt::LeftButton, Qt::LeftButton, Qt::NoModifier );
    }
    QGraphicsView::mousePressEvent( event );
}

void CircuitView::mouseMoveEvent( QMouseEvent* event )
{
    if( KeyboardController::self()->handleMove( event->pos() ) )   // Dragging a shape's corner
    {
        event->accept();
        KeyboardController::self()->mouseMoved( event->pos() );
        return;
    }
    if( m_waitForDragStart )
    {
        m_waitForDragStart = false;

        if( event->modifiers() & Qt::ControlModifier
         && event->modifiers() & Qt::ShiftModifier
         && !m_circuit->selectedItems().isEmpty() )     // Start Copy by drag
        {
            event->accept();
            m_circuit->beginCircuitBatch();     // Do this to force paste() to not save changes
            m_circuit->copy( m_mousePressPos ); // Component move after paste() will save changes
            m_circuit->paste( event->pos() );   // paste() will call beginUndoStep()
        }
    }
    QGraphicsView::mouseMoveEvent( event );
    KeyboardController::self()->mouseMoved( event->pos() );
    Inspector::self()->poll( event->modifiers() & Qt::AltModifier );   // ⌥: live inspection
}

void CircuitView::leaveEvent( QEvent* event )
{
    QGraphicsView::leaveEvent( event );
    if( !Inspector::self()->shownOn() && !Inspector::self()->shownOnWire() ) Inspector::self()->clear();
}

// Only a click gives the canvas the keyboard, never the mouse merely passing over it
// (specs/sim-control.md §3.1): hovering would take the keys from the simulation or a field
void CircuitView::enterEvent( QEvent* event )
{
    QGraphicsView::enterEvent( event );
}

void CircuitView::focusInEvent( QFocusEvent* event )
{
    QGraphicsView::focusInEvent( event );
    KeyboardController::self()->setFocused( true );
}

void CircuitView::focusOutEvent( QFocusEvent* event )
{
    QGraphicsView::focusOutEvent( event );
    KeyboardController::self()->setFocused( false );
}

// The item a click at pos lands on, as for itemAt(), but a locked part and its labels are
// passed through (specs/parts-pane.md §10.2): a click there is on empty canvas (the cross
// goes there, a drag is a rubber band). Its pins and controls (switch buttons) still count
QGraphicsItem* CircuitView::hitItem( QPoint pos )
{
    for( QGraphicsItem* it : items( pos ) )
    {
        QGraphicsItem* top = it;
        while( top->parentItem() ) top = top->parentItem();
        Component* c = ( top->type() == QGraphicsItem::UserType+1 ) ? qgraphicsitem_cast<Component*>( top ) : nullptr;
        if( c && c->isLocked() && !( it->acceptedMouseButtons() & Qt::LeftButton ) ) continue;
        if( c && c->isLocked() && it != top && it->type() != QGraphicsProxyWidget::Type
         && !dynamic_cast<Pin*>( it ) ) continue;      // Labels, badges, gauges of a locked part
        return it;
    }
    return nullptr;
}

void CircuitView::mouseReleaseEvent( QMouseEvent* event )
{
    if( event->button() == Qt::LeftButton && KeyboardController::self()->handleRelease() )
    {
        event->accept();
        return;
    }
    if( event->button() == Qt::MidButton )
    {
        event->accept();
        QMouseEvent eve( QEvent::MouseButtonRelease, event->pos(),
            Qt::LeftButton, Qt::LeftButton, Qt::NoModifier   );

        QGraphicsView::mouseReleaseEvent( &eve );
        setDragMode( QGraphicsView::RubberBandDrag );
    }
    else QGraphicsView::mouseReleaseEvent( event );

    if( event->button() == Qt::LeftButton && m_kbdPressEmpty
     && ( event->pos()-m_kbdPressPos ).manhattanLength() < 4 )   // A click, not a rubber band
        KeyboardController::self()->clickedEmpty( mapToScene( event->pos() ) );
    m_kbdPressEmpty = false;
}

void CircuitView::overrideCursor( const QCursor &cursor )
{
    setDragMode( QGraphicsView::ScrollHandDrag );
    setCursor( cursor );
    setDragMode( QGraphicsView::RubberBandDrag );
}

void CircuitView::contextMenuEvent( QContextMenuEvent* event )
{
    if( Linker::m_selecComp ){ // Cancel link to components
        Linker::stopLinking();
        return;
    }
    QGuiApplication::restoreOverrideCursor();
    QGraphicsView::contextMenuEvent( event );

    if( m_circuit->is_constarted() ) m_circuit->deleteNewConnector();
    else if( !event->isAccepted() )
    {
        QPointF eventPos = mapToScene( event->globalPos() ) ;
        m_eventpoint = mapToScene( event->pos()  );

        QMenu menu;

        menu.addSeparator();

        QAction* pasteAction = menu.addAction(QIcon(":/paste.svg"),tr("Paste")+"\t"+KeyText::native("Ctrl+V"));
        connect( pasteAction, &QAction::triggered,
                        this, &CircuitView::slotPaste, Qt::UniqueConnection );

        QAction* undoAction = menu.addAction(QIcon(":/undo.svg"),tr("Undo")+"\t"+KeyText::native("Ctrl+Z"));
        connect( undoAction, &QAction::triggered,
                  m_circuit, &Circuit::undo, Qt::UniqueConnection );

        QAction* redoAction = menu.addAction(QIcon(":/redo.svg"),tr("Redo")+"\t"+KeyText::native("Ctrl+Y"));
        connect( redoAction, &QAction::triggered,
                  m_circuit, &Circuit::redo, Qt::UniqueConnection );

        menu.addSeparator();

        QAction* importCircAct = menu.addAction(QIcon(":/open.svg"), tr("Import Circuit") );
        connect(importCircAct, &QAction::triggered,
                         this, &CircuitView::importCirc, Qt::UniqueConnection );

        QAction* saveImgAct = menu.addAction( QIcon(":/saveimage.svg"), tr("Export as Image (PNG, SVG)...") );
        connect( saveImgAct, &QAction::triggered,
                       this, &CircuitView::saveImage, Qt::UniqueConnection );

        QAction* fontsAct = menu.addAction( tr("Convert Fonts to Default") );
        fontsAct->setToolTip( tr("Text components: use the default fonts (Inter, JetBrains Mono)") );
        connect( fontsAct, &QAction::triggered, [this](){
            int n = m_circuit->convertFontsToDefault();
            qDebug() << "[Fonts] context menu: converted" << n << "Text components";
        });

        /*QAction* createBomAct = menu.addAction(QIcon(":/savecirc.png"), tr("Bill of Materials") );
        connect(createBomAct, &QAction::triggered,
                   m_circuit, &Circuit::bom, Qt::UniqueConnection );*/

        menu.exec( mapFromScene( eventPos ) );
}   }

QRectF CircuitView::selectedRect()
{
    QRectF rect;
    for( QGraphicsItem* item : m_circuit->items() )
        if( item->isSelected() ) rect |= item->sceneBoundingRect();
    return rect;
}

void CircuitView::zoomToFit()
{
    QRectF rect = m_circuit->itemsBoundingRect();
    fitInView( rect, Qt::KeepAspectRatio );
}

void CircuitView::zoomSelected()
{
    fitInView( selectedRect(), Qt::KeepAspectRatio );
}

void CircuitView::zoomOne()
{
    resetMatrix();
    m_scale = 1;
}

void CircuitView::importCirc() { Circuit::self()->importCircuit(); }

void CircuitView::slotPaste() { m_circuit->paste( m_eventpoint ); }

void CircuitView::saveImage() { ExportDialog::run( this ); }
