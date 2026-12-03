/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <algorithm>
#include <functional>
#include <QtMath>
#include <math.h>

#include <QDebug>
#include <QTimer>
#include <QFontMetrics>
#include <QGraphicsProxyWidget>

#include <QGraphicsColorizeEffect>

#include "component.h"
#include "statusview.h"
#include "keytext.h"
#include "keyboardcontroller.h"
#include "theme.h"
#include "label.h"
#include "mainwindow.h"
#include "connector.h"
#include "connectorline.h"
#include "circuitwidget.h"
#include "circuit.h"
#include "utils.h"
#include "propdialog.h"
#include "linker.h"
#include "pin.h"
#include "taborder.h"

#include "doubleprop.h"
#include "boolprop.h"
#include "intprop.h"
#include "stringprop.h"
#include "pointprop.h"
#include "statelog.h"
#include "simulator.h"

#define tr(str) simulideTr("Component",str)

int  Component::m_error = 0;
bool Component::m_boardMode = false;

Component::Component( QString type, QString id )
         : CompBase( type, id )
         , QGraphicsItem()
{
    m_help = "";
    m_Hflip  = 1;
    m_Vflip  = 1;
    m_color  = QColor( Qt::white );

    m_backPixmap = NULL;
    //m_group = NULL;

    m_showId     = false;
    m_showVal    = false;
    m_statusLevel = -1;
    m_moving     = false;
    m_isMainComp = false;
    m_hidden     = false;
    m_crashed    = false;
    m_warning    = false;
    m_graphical  = false;
    m_isLinker   = false;
    m_linkedTo   = nullptr;
    m_background = "";
    m_showProperty = "";
    m_selPin = nullptr;
    m_selPinManual = false;
    m_linkNumber = -1;

    m_boardPos = QPointF(-1e6,-1e6 );
    m_boardRot = -1e6;
    m_circPos  = QPointF(0, 0);
    m_circRot  = 0;
    m_boardHflip = 1;
    m_boardVflip = 1;
    m_circHflip = 1;
    m_circVflip = 1;

    m_labelAuto    = true;      // New parts: name and value on one line (specs/label-layout.md)
    m_labelsQueued = false;
    m_idDefRot = m_valDefRot = 0;

    QFont font;
    font.setFamily( MainWindow::self()->defaultFontName() );
    font.setPixelSize( 10 );
    font.setLetterSpacing( QFont::PercentageSpacing, 100 );
#ifdef _WIN32
    font.setLetterSpacing( QFont::PercentageSpacing, 90 );
#endif

    m_idLabel = new Label();
    m_idLabel->setComponent( this );
    m_idLabel->setDefaultTextColor( Theme::idLabel() );
    font.setPixelSize( 8 );     // Same size as the value: one line (specs/label-layout.md)
    m_idLabel->setFont( font );
    setLabelPos(-16,-24, 0 );
    setShowId( false );
    
    m_valLabel = new Label();
    m_valLabel->setComponent( this );
    m_valLabel->setDefaultTextColor( Theme::valLabel() );
    setValLabelPos(-16, 20, 0 );
    font.setPixelSize( 8 );
    m_valLabel->setFont( font );
    m_valLabel->setVisible( false );

    if( !id.contains("-") ) id.prepend( type+"-" );
    setIdLabel( id );

    setCursor( Qt::OpenHandCursor );
    setFlag( QGraphicsItem::ItemIsSelectable, true );

    addPropGroup( { "CompBase", {
new StrProp <Component>("itemtype","","", this, &Component::itemType,  &Component::setItemType ),
new StrProp <Component>("CircId"  ,"","", this, &Component::getUid,    &Component::setUid ),
new BoolProp<Component>("mainComp","","", this, &Component::isMainComp,&Component::setMainComp ),// Related to Subcircuit:
new StrProp <Component>("ShowProp","","", this, &Component::showProp,  &Component::setShowProp ),
    }, groupHidden | groupNoCopy } );

    addPropGroup( { "Lock", {                     // specs/parts-pane.md §10: written only when locked
new StrProp <Component>("Locked","","", this, &Component::lockedStr, &Component::setLockedStr ),
new StrProp <Component>("tabIndex","","", this, &Component::tabIndexStr, &Component::setTabIndexStr ),   // §12
new StrProp <Component>("Disabled","","", this, &Component::disabledStr, &Component::setDisabledStr ),  // specs/part-disable.md
    }, groupHidden | groupNoCopy } );

    addPropGroup( { "CompGraphic", {
new BoolProp <Component>("Show_id"  ,"","", this, &Component::showId,    &Component::setShowId ),
new BoolProp <Component>("Show_Val" ,"","", this, &Component::showVal,   &Component::setShowVal ),
new PointProp<Component>("Pos"      ,"","", this, &Component::position,  &Component::setPosition ),
new DoubProp <Component>("rotation" ,"","", this, &Component::getAngle,  &Component::setAngle ),
new IntProp  <Component>("hflip"    ,"","", this, &Component::hflip,     &Component::setHflip ),
new IntProp  <Component>("vflip"    ,"","", this, &Component::vflip,     &Component::setVflip ),
new StrProp  <Component>("label"    ,"","", this, &Component::idLabel,   &Component::setIdLabel ),
new PointProp<Component>("idLabPos" ,"","", this, &Component::getIdPos,  &Component::setIdPos ),
new IntProp  <Component>("labelrot" ,"","", this, &Component::getIdRot,  &Component::setIdRot ),
new PointProp<Component>("valLabPos","","", this, &Component::getValPos, &Component::setValPos ),
new IntProp  <Component>("valLabRot","","", this, &Component::getValRot, &Component::setValRot ),
// After the positions: a file without it (older) leaves the part on its saved positions
new BoolProp <Component>("labelAuto","","", this, &Component::labelAuto, &Component::setLabelAuto ),
    }, groupHidden | groupNoCopy } );

    addPropGroup( { "Board", {                   // Board properties
new PointProp<Component>("boardPos", "","", this, &Component::boardPos, &Component::setBoardPos ),
new PointProp<Component>("circPos" , "","", this, &Component::circPos,  &Component::setCircPos ),
new DoubProp <Component>("boardRot", "","", this, &Component::boardRot, &Component::setBoardRot ),
new DoubProp <Component>("circRot" , "","", this, &Component::circRot,  &Component::setCircRot ),
new IntProp  <Component>("boardHflip" ,"","", this, &Component::boardHflip,  &Component::setBoardHflip ),
new IntProp  <Component>("boardVflip" ,"","", this, &Component::boardVflip,  &Component::setBoardVflip ),
    }, groupHidden | groupNoCopy } );
}
Component::~Component(){ delete m_stateLog; }

void Component::enableStates( bool show )
{
    if( !m_stateLog ) m_stateLog = new StateLog();
    m_showState = show;
}

ComProperty* Component::showStateProp()
{
    return new BoolProp<Component>("Show_State", tr("Show State"),"", this, &Component::showState, &Component::setShowState );
}

void Component::reportState( QString text, int level )
{
    if( m_stateLog ) m_stateLog->report( text, level, Simulator::self()->circTime() );
}

void Component::clearStates()
{
    if( m_stateLog ) m_stateLog->clear();
}

bool Component::setPropStr( QString prop, QString val )
{
    if     ( prop =="id" )        m_idLabel->setPlainText( val );       // Old: TODELETE
    else if( prop =="objectName") return true;                          // Old: TODELETE

    else if( prop =="x" )         setX( val.toInt() );                  // Old: TODELETE
    else if( prop =="y" )         setY( val.toInt() );                  // Old: TODELETE

    else if( prop =="labelx" )    m_idLabel->m_labelx = val.toInt();    // Old: TODELETE
    else if( prop =="labely" )    m_idLabel->m_labely = val.toInt();    // Old: TODELETE

    else if( prop =="valLabelx" ) m_valLabel->m_labelx = val.toInt();   // Old: TODELETE
    else if( prop =="valLabely" ) m_valLabel->m_labely = val.toInt();   // Old: TODELETE

    else if( prop =="Unit" )                                            // Old: TODELETE
    {
        val = val.remove(" ").replace("u","µ");
        if( !val.isEmpty() )
        {
            ComProperty* p =  m_propHash.value( m_showProperty );
            if( !p ) return true;
            QString un = p->unit();
            if( val == un ) return true;
            QString vstr = p->getValStr().replace( un, val );
            p->setValStr( vstr );
        }
    }
    else if( prop =="ValLabelText" ) setValLabelText( val );
    else return CompBase::setPropStr( prop, val );
    return true;
}

void Component::substitution( QString &propName ) // static, Old: TODELETE
{
    if     ( propName == "Volts"       ) propName = "Voltage";
    else if( propName == "id"          ) propName = "label";
    else if( propName == "Duty_Square" ) propName = "Duty";
    else if( propName == "S_R_Inverted") propName = "Reset_Inverted";
    else if( propName == "Show_res"
          || propName == "Show_Volt"
          || propName == "Show_volt"
          || propName == "Show_Amp"
          || propName == "Show_Ind"
          || propName == "Show_Ind"
          || propName == "Show_Cap" )    propName = "Show_Val";
   /// else if( propName == "Inverted")    propName = "InvertOuts";
}

std::vector<Pin*> Component::pinsClockwise()
{
    std::vector<Pin*> pins;
    if( itemType() == "Node" ) return pins;
    for( Pin* p : getPins() ) if( p && p->isVisible() ) pins.push_back( p );
    if( pins.size() < 2 ) return pins;

    QPointF c( 0, 0 );
    for( Pin* p : pins ) c += p->scenePos();
    c /= (double)pins.size();
    // Scene y points down, so a growing atan2 angle turns clockwise on screen
    std::stable_sort( pins.begin(), pins.end(), [c]( Pin* a, Pin* b ){
        QPointF da = a->scenePos()-c, db = b->scenePos()-c;
        double aa = qAtan2( da.y(), da.x() ), ab = qAtan2( db.y(), db.x() );
        if( qAbs( aa-ab ) > 1e-6 ) return aa < ab;
        return QPointF::dotProduct( da, da ) < QPointF::dotProduct( db, db );
    });
    return pins;
}

Pin* Component::selectedPin()
{
    if( m_selPin )         // Fast path (called from Pin::paint): still one of our visible pins
    {
        std::vector<Pin*> all = getPins();
        if( std::find( all.begin(), all.end(), m_selPin ) != all.end() && m_selPin->isVisible()
         && itemType() != "Node" ) return m_selPin;
    }
    std::vector<Pin*> pins = pinsClockwise();
    if( pins.empty() ) return nullptr;
    if( m_selPin && std::find( pins.begin(), pins.end(), m_selPin ) != pins.end() ) return m_selPin;

    Pin* best = pins.front();                // Auto: topmost, then rightmost
    for( Pin* p : pins )
    {
        QPointF a = p->scenePos(), b = best->scenePos();
        if( a.y() < b.y()-0.5 || ( qAbs( a.y()-b.y() ) <= 0.5 && a.x() > b.x() ) ) best = p;
    }
    m_selPin = best;
    m_selPinManual = false;
    return best;
}

void Component::setSelectedPin( Pin* pin, bool manual )
{
    Pin* old = selectedPin();
    m_selPin = pin;
    m_selPinManual = manual;
    if( old ) old->update();
    if( pin ) pin->update();
}

Pin* Component::stepSelectedPin( int dir )
{
    std::vector<Pin*> pins = pinsClockwise();
    Pin* cur = selectedPin();
    if( !cur ) return nullptr;
    int n = pins.size();
    int i = std::find( pins.begin(), pins.end(), cur ) - pins.begin();
    Pin* next = pins[ ( ( i+dir ) % n + n ) % n ];
    setSelectedPin( next, true );
    return next;
}

QVariant Component::itemChange( GraphicsItemChange change, const QVariant &value )
{
    if( change == QGraphicsItem::ItemSelectedHasChanged )   // Selected pin: highlight or accent
        for( Pin* p : m_pin ) if( p ) p->update();

    if( m_disabled && ( change == QGraphicsItem::ItemPositionHasChanged
                     || change == QGraphicsItem::ItemSceneHasChanged
                     || change == QGraphicsItem::ItemRotationHasChanged
                     || change == QGraphicsItem::ItemTransformHasChanged ) ) updateDisabledTag();

    if( m_isLinker && change == QGraphicsItem::ItemSelectedChange && value == false ) // Hide linked Components
    {
        Linker* linker = dynamic_cast<Linker*>(this);
        linker->showLinked( false );
    }
    return QGraphicsItem::itemChange( change, value );
}

void Component::mousePressEvent( QGraphicsSceneMouseEvent* event )
{
    if( this->parentItem() )
    {
        Component* parentComp = static_cast<Component*>( this->parentItem() );
        parentComp->mousePressEvent( event );
        return;
    }
    if( event->button() == Qt::LeftButton )
    {
        event->accept();
        if( Linker::m_selecComp ){
            Linker::m_selecComp->compSelected( this );
        }
        else if( event->modifiers() & Qt::ControlModifier )
        {
            if( itemType() == "Node" )                    // A dot: as the keyboard walk selects it (K9d)
                KeyboardController::self()->walkFromMouse( 2, m_id, -1, scenePos().toPoint() );
            else setSelected( !isSelected() );            // A part: toggled in the selection
        }
        else{
            QList<QGraphicsItem*> itemlist = Circuit::self()->selectedItems();
            if( !isSelected() )     // Unselect everything and select this
            {
                for( QGraphicsItem* item : itemlist ) item->setSelected( false );
                setSelected( true );
                if( m_isLinker && isSelected() ) // Show/Hide linked Components (we are not linking right now)
                {
                    Linker* linker = dynamic_cast<Linker*>(this);
                    linker->showLinked( true );
                }
            }
            else{                   // Deselect childs
                for( QGraphicsItem* item : itemlist )
                {
                    QList<QGraphicsItem*> childs = item->childItems();
                    for( QGraphicsItem* child : childs ) child->setSelected( false );
            }   }
            setCursor( Qt::ClosedHandCursor );
        }
        QApplication::focusWidget()->clearFocus();
        CircuitView::self()->setFocus();
}   }

void Component::mouseMoveEvent( QGraphicsSceneMouseEvent* event )
{
    if( this->parentItem() )
    {
        Component* parentComp = static_cast<Component*>( this->parentItem() );
        parentComp->mouseMoveEvent( event );
        if( !m_hidden ) moveSignal();
        return;
    }
    event->accept();
    
    QPointF delta( 0, 0 );
    if( m_boardMode && event->modifiers() == Qt::ControlModifier )
         delta = event->scenePos() - event->lastScenePos();
    else delta = toGrid( event->scenePos()) - toGrid(event->lastScenePos() );

    if( !(fabs( delta.x() )> 0) && !(fabs( delta.y() )> 0) ) return;

    Circuit::self()->moveSelection( delta, !m_moving );  // The first move of a drag saves the undo step
    m_moving = true;
}

void Component::mouseReleaseEvent( QGraphicsSceneMouseEvent* event )
{
    if( this->parentItem() )
    {
        Component* parentComp = static_cast<Component*>( this->parentItem() );
        parentComp->mouseReleaseEvent( event );
        return;
    }
    event->accept();
    setCursor( Qt::OpenHandCursor );

    if( m_moving ) m_moving = false;

    Circuit::self()->update();
}

void Component::mouseDoubleClickEvent( QGraphicsSceneMouseEvent* event )
{
    if( this->parentItem() )
    {
        Component* parentComp = static_cast<Component*>( this->parentItem() );
        parentComp->mouseDoubleClickEvent( event );
        return;
    }
    if( event->button() == Qt::LeftButton ) slotProperties();
}

void Component::contextMenuEvent( QGraphicsSceneContextMenuEvent* event )
{
    if( this->parentItem() )
    {
        Component* parentComp = static_cast<Component*>( this->parentItem() );
        parentComp->contextMenuEvent( event );
    }
    else if( m_locked ){ event->accept(); lockedMenu( event ); }   // Unlock, Properties, Show in Parts pane
    else if( !acceptedMouseButtons() ) event->ignore();
    else{
        event->accept();
        QMenu* menu = new QMenu();
        contextMenu( event, menu );
        menu->deleteLater();
}   }

void Component::contextMenu( QGraphicsSceneContextMenuEvent* event, QMenu* menu )
{
    if( !event && m_isMainComp ) // Main Component in Subcircuit
    {
        QAction* propertiesAction = menu->addAction( QIcon( ":/properties.svg"),tr("Properties") );
        QObject::connect( propertiesAction, &QAction::triggered, [=](){ slotProperties(); } );
        menu->addSeparator();
        return;
    }
    m_eventpoint = mapToScene( toGrid(event->pos()) );

    QAction* copyAction = menu->addAction(QIcon(":/copy.svg"),tr("Copy")+"\t"+KeyText::native("Ctrl+C"));
    QObject::connect( copyAction, &QAction::triggered, [=](){ slotCopy(); } );

    QAction* cutAction = menu->addAction(QIcon(":/cut.svg"),tr("Cut")+"\t"+KeyText::native("Ctrl+X"));
    QObject::connect( cutAction, &QAction::triggered, [=](){ slotCut(); } );

    QAction* removeAction = menu->addAction( QIcon( ":/remove.svg"),tr("Remove")+"\t"+KeyText::native("Del") );
    QObject::connect( removeAction, &QAction::triggered, [=](){ slotRemove(); } );

    /*QAction* groupAction = menu->addAction( QIcon( ":/group.png"),tr("Group") );
    QObject::connect( groupAction, &QAction::triggered, [=](){ slotGroup())(); } );*/
    
    QAction* propertiesAction = menu->addAction( QIcon( ":/properties.svg"),tr("Properties") );
    QObject::connect( propertiesAction, &QAction::triggered, [=](){ slotProperties(); } );

    QAction* lockAction = menu->addAction( tr("Lock")+"\t"+KeyText::native("Ctrl+Shift+K") );   // specs/parts-pane.md §10
    QObject::connect( lockAction, &QAction::triggered, [=](){
        QList<Component*> parts;
        if( isSelected() )
            for( QGraphicsItem* it : Circuit::self()->selectedItems() )
                if( Component* c = dynamic_cast<Component*>( it ) ) if( !c->parentItem() && c->itemType() != "Node" ) parts.append( c );
        if( !parts.contains( this ) ) parts = { this };
        Circuit::self()->lockParts( parts, true );
    });
    QAction* disableAction = menu->addAction( m_disabled ? tr("Enable (fitted)") : tr("Disable (not fitted)") );   // specs/part-disable.md
    QObject::connect( disableAction, &QAction::triggered, [=](){
        QList<Component*> parts;
        if( isSelected() )
            for( QGraphicsItem* it : Circuit::self()->selectedItems() )
                if( Component* c = dynamic_cast<Component*>( it ) ) if( !c->parentItem() && c->itemType() != "Node" ) parts.append( c );
        if( !parts.contains( this ) ) parts = { this };
        Circuit::self()->disableParts( parts, !m_disabled );
    });
    TabOrder::addMenu( menu, this );                 // Tab order submenu (specs/parts-pane.md §12)
    menu->addSeparator();

    QAction* rotateCWAction = menu->addAction( QIcon( ":/rotatecw.svg"),tr("Rotate CW")+"\t"+KeyText::native("Ctrl+R") );
    QObject::connect( rotateCWAction, &QAction::triggered, [=](){ rotateCW(); } );

    QAction* rotateCCWAction = menu->addAction(QIcon( ":/rotateccw.svg"),tr("Rotate CCW")+"\t"+KeyText::native("Ctrl+Shift+R") );
    QObject::connect( rotateCCWAction, &QAction::triggered, [=](){ rotateCCW(); } );

    QAction* rotateHalfAction = menu->addAction(QIcon(":/rotate180.svg"),tr("Rotate 180") );
    QObject::connect( rotateHalfAction, &QAction::triggered, [=](){ rotateHalf(); } );
    
    QAction* H_flipAction = menu->addAction(QIcon(":/hflip.svg"),tr("Horizontal Flip")+"\t"+KeyText::native("Ctrl+L") );
    QObject::connect( H_flipAction, &QAction::triggered, [=](){ slotH_flip(); } );
    
    QAction* V_flipAction = menu->addAction(QIcon(":/vflip.svg"),tr("Vertical Flip")+"\t"+KeyText::native("Ctrl+Shift+L") );
    QObject::connect( V_flipAction, &QAction::triggered, [=](){ slotV_flip(); } );

    menu->exec(event->screenPos());
}

void Component::slotCopy()
{
    if( !isSelected() ) Circuit::self()->clearSelection();
    setSelected( true );
    Circuit::self()->copy( m_eventpoint );
}

void Component::slotCut()
{
    if( lockRefused( tr("cut") ) ) return;
    if( !isSelected() ) Circuit::self()->clearSelection();
    setSelected( true );
    Circuit::self()->copy( m_eventpoint );
    Circuit::self()->removeItems();
}

void Component::slotRemove()
{
    if( lockRefused( tr("deleted") ) ) return;
    if( !isSelected() ){
        Circuit::self()->clearSelection();
        setSelected( true );
    }
    Circuit::self()->removeItems();
}

void Component::slotGroup()
{
    /*if( !m_group )
    {
        m_group = Circuit::self()->createItemGroup(Circuit::self()->selectedItems());
    }*/
}

void Component::remove()
{
    for( uint i=0; i<m_pin.size(); i++ )
        if( m_pin[i] ) m_pin[i]->removeConnector();

    if( m_linkedTo ) m_linkedTo->removeLinked( this );

    Circuit::self()->compRemoved( true );
}

void Component::deletePin( Pin* pin )
{
    pin->removeConnector();
    m_signalPin.removeAll( pin );
    delete pin;
}

void Component::slotProperties()
{
    if( !m_propDialog )
    {
        if( m_help == "" )
        {
            QString name = m_type;

            if( m_type == "Subcircuit"|| m_type == "MCU" ) findHelp();
            else m_help = MainWindow::self()->getHelp( name, false );
        }
        m_propDialog = new PropDialog( CircuitWidget::self(), m_help );
        m_propDialog->setComponent( this );
    }
    m_propDialog->show();
    m_propDialog->adjustWidgets();
    m_propDialog->raise();
}

void Component::slotH_flip()
{
    if( lockRefused( tr("flipped") ) ) return;
    if( !m_hidden ) Circuit::self()->saveCompChange( m_id, "hflip", getPropStr("hflip") );
    m_Hflip = -m_Hflip;
    setflip();
}

void Component::slotV_flip()
{
    if( lockRefused( tr("flipped") ) ) return;
    if( !m_hidden ) Circuit::self()->saveCompChange( m_id, "vflip", getPropStr("vflip") );
    m_Vflip = -m_Vflip;
    setflip();
}

void Component::setHflip( int hf )
{
    if( hf != 1 && hf != -1 ) hf = 1;
    m_Hflip = hf;
    setflip();
}

void Component::setVflip( int vf )
{
    if( vf != 1 && vf != -1 ) vf = 1;
    m_Vflip = vf;
    setflip();
}

void Component::setflip()
{
    setTransform( QTransform::fromScale( m_Hflip, m_Vflip ) );
    m_idLabel->setTransform( QTransform::fromScale( m_Hflip, m_Vflip ) );
    m_valLabel->setTransform( QTransform::fromScale( m_Hflip, m_Vflip ) );
    m_idLabel->updtLabelPos();
    m_valLabel->updtLabelPos();
    for( Pin* pin : m_signalPin ) pin->flip( m_Hflip, m_Vflip );

    if( !m_hidden ) moveSignal();    // Used by sockets
}

void Component::rotateCW()   { rotateAngle( 90 ); }
void Component::rotateCCW()  { rotateAngle(-90 ); }
void Component::rotateHalf() { rotateAngle(-180); }

void Component::rotateAngle( double a )
{
    if( lockRefused( tr("rotated") ) ) return;
    if( !m_hidden ) Circuit::self()->saveCompChange( m_id, "rotation", getPropStr("rotation") );
    Component::setRotation( rotation() + a*m_Hflip*m_Vflip );
    if( !m_hidden ) moveSignal();
}

QString Component::idLabel() { return m_idLabel->toPlainText(); }
void Component::setIdLabel( QString id ) { m_idLabel->setPlainText( id ); m_idLabel->updtLabelPos(); layoutLabels(); }

QPointF Component::getIdPos() { return m_idLabel->getLabelPos(); }
void Component::setIdPos( QPointF p ) // Saved or set: manual
{
    setLabelAuto( false );
    m_idLabel->setLabelPos( p );
    m_idLabel->updtLabelPos();   // Move it now (a CLI `comp set idLabPos=` moved it only on reload)
}

int Component::getIdRot() { return m_idLabel->getAngle(); }
void Component::setIdRot( int r ) { setLabelAuto( false ); m_idLabel->setAngle(r); }

void Component::setLabelPos( float x, float y, int rot ) // The part's default
{
    m_idDefPos = QPointF( x, y );
    m_idDefRot = rot;
    m_idLabel->m_labelx = x;
    m_idLabel->m_labely = y;
    m_idLabel->m_labelrot = rot;
    m_idLabel->updtLabelPos();
    layoutLabels();
}
void Component::updtLabelPos() { m_idLabel->updtLabelPos(); }

void Component::setShowId( bool show ) { m_idLabel->setVisible( show ); m_showId = show; layoutLabels(); }
QString Component::statusLevelStr( int level )
{
    switch( level ){
        case stOff:   return "off";
        case stOn:    return "on";
        case stWait:  return "wait";
        case stFault: return "fault";
    }
    return "";
}

void Component::setShowVal( bool show ) { m_valLabel->setVisible( show ); m_showVal = show; layoutLabels(); }

QPointF Component::getValPos() { return m_valLabel->getLabelPos(); }
void Component::setValPos( QPointF p ) // Saved or set: manual
{
    setLabelAuto( false );
    m_valLabel->setLabelPos( p );
    m_valLabel->updtLabelPos();
}

int Component::getValRot() { return m_valLabel->getAngle(); }
void Component::setValRot( int r ) { setLabelAuto( false ); m_valLabel->setAngle(r); }

void Component::setValLabelPos( float x, float y, int rot ) // The part's default
{
    m_valDefPos = QPointF( x, y );
    m_valDefRot = rot;
    m_valLabel->m_labelx = x;
    m_valLabel->m_labely = y;
    m_valLabel->m_labelrot = rot;
    m_valLabel->updtLabelPos();
    layoutLabels();
}

void Component::updtValLabelPos() { m_valLabel->updtLabelPos(); }

void Component::setValLabelText( QString t ) { m_valLabel->setPlainText( t ); m_valLabel->updtLabelPos(); layoutLabels(); }

//--- Name and value on one line (specs/label-layout.md) --------------------

void Component::setLabelAuto( bool a )
{
    if( a == m_labelAuto ) return;
    m_labelAuto = a;
    qDebug() << "[labels]" << getUid() << ( a ? "automatic placement" : "manual placement" );
    if( a ) layoutLabels();
}

void Component::labelMovedByHand() { setLabelAuto( false ); }

void Component::layoutLabels()
{
    if( !m_labelAuto || m_labelsQueued || !m_idLabel || !m_valLabel ) return;
    m_labelsQueued = true;
    // Deferred: the part may still be setting its size, pins and properties. The label is the
    // context object, so the call is dropped if the part (and its labels) are deleted first.
    QTimer::singleShot( 0, m_idLabel, [this](){ m_labelsQueued = false; doLayoutLabels(); } );
}

void Component::doLayoutLabels()
{
    if( !m_labelAuto ) return;
    if( m_idDefRot || m_valDefRot ) return;          // Rotated defaults (probe, rail, ...): keep them

    QList<Label*> shown;
    if( m_showId  && !m_idLabel->toPlainText().isEmpty()  ) shown.append( m_idLabel );
    if( m_showVal && !m_valLabel->toPlainText().isEmpty() ) shown.append( m_valLabel );
    if( shown.isEmpty() ) return;

    // Outline: the part's bounding rectangle plus its pins and widgets (dials), in part coordinates
    QRectF out = boundingRect();
    for( QGraphicsItem* it : childItems() )
    {
        if( !it->isVisible() ) continue;
        Pin* pin = dynamic_cast<Pin*>( it );
        if( pin || dynamic_cast<QGraphicsProxyWidget*>( it ) )
            out |= it->mapRectToParent( it->boundingRect() );
    }
    // Side: where the part keeps its value label by default, or its name when the value is hidden
    Label*  ref    = m_showVal ? m_valLabel : m_idLabel;
    QPointF refPos = m_showVal ? m_valDefPos : m_idDefPos;
    QFontMetrics fm( ref->font() );
    QPointF c = refPos + QPointF( fm.horizontalAdvance( ref->toPlainText() )/2.0, fm.height()/2.0 );

    enum { ABOVE, BELOW, LEFT, RIGHT } side;
    if     ( c.y() < out.top() )    side = ABOVE;
    else if( c.y() > out.bottom() ) side = BELOW;
    else if( c.x() > out.right() )  side = RIGHT;
    else if( c.x() < out.left() )   side = LEFT;
    else side = ( c.y() < out.center().y() ) ? ABOVE : BELOW;

    const double gap = 2;
    double space  = qMax( 5.0, 1.5*QFontMetrics( m_valLabel->font() ).horizontalAdvance(' ') );
    double height = 0, total = 0;
    QList<double> widths;
    for( Label* l : shown ){
        QFontMetrics lfm( l->font() );
        widths.append( lfm.horizontalAdvance( l->toPlainText() ) );
        total += widths.last();
        height = qMax( height, (double)lfm.height() );
    }
    total += space*( shown.size()-1 );

    double x, y;
    switch( side ){
        case ABOVE: x = out.center().x()-total/2; y = out.top()-gap-height;     break;
        case BELOW: x = out.center().x()-total/2; y = out.bottom()+gap;         break;
        case RIGHT: x = out.right()+gap;          y = out.center().y()-height/2; break;
        default:    x = out.left()-gap-total;     y = out.center().y()-height/2; break;
    }
    static const char* sideName[] = { "above", "below", "left", "right" };
    qDebug() << "[labels]" << getUid() << sideName[side] << "line at" << x << y << "width" << total
             << "outline" << out << ( shown.size() == 2 ? "name + value" : ( shown[0] == m_idLabel ? "name" : "value" ) );

    for( int i=0; i<shown.size(); ++i ){            // Same top, same font: same baseline
        Label* l = shown[i];
        l->m_labelx = x;
        l->m_labely = y;
        l->m_labelrot = 0;
        l->updtLabelPos();
        x += widths[i]+space;
    }
}
QString Component::getValLabelText() { return m_valLabel->toPlainText(); }

QString Component::showProp()
{
    if( m_showVal ) return m_showProperty;
    else            return "";
}

void Component::setShowProp( QString prop )
{
    m_showProperty = prop;
    setShowVal( !(prop.isEmpty()) );
}

QString Component::valueProperty()
{
    ComProperty* p = m_propHash.value( m_showProperty );
    if( !p ) return "";
    QString t = p->type();
    if( t == "double" || t == "int" || t == "uint" ) return m_showProperty;
    return "";
}

void Component::moveSignal()
{
    for( Pin* pin : m_signalPin ) pin->isMoved();
}

void Component::addSignalPin( Pin* pin )
{
    if( !m_signalPin.contains( pin ) ) m_signalPin.append( pin );
}

void Component::remSignalPin( Pin* pin )
{
    m_signalPin.removeAll( pin );
}

bool Component::setLinkedTo( Linker* li )
{
    if( li && m_linkedTo ) return false;
    if( !li ) m_linkNumber = -1;
    m_linkedTo = li;
    update();
    return true;
}

void Component::setHidden( bool hid, bool hidArea, bool hidLabel )
{
    m_hidden = hid;

    if( m_graphical ) { for( Pin* pin : m_pin ) pin->setVisible( !hid ); }
    else this->setVisible( !hid );

    if( hidLabel ){
        m_valLabel->setVisible( false );
        m_idLabel->setVisible( false );
    }else{
        m_valLabel->setVisible( m_showVal );
        m_idLabel->setVisible( m_showId );
    }
}

void Component::setBackground( QString bck )
{
    m_background = MainWindow::self()->getDataFilePath("images")+"/"+bck;
    if( !QFile::exists( m_background ) ) m_background = ":/"+bck; // Image not in simulide data folder, use hardcoded image

    m_backPixmap = new QPixmap( m_background );
    m_background = bck;
}

/*QString Component::print()
{
    if( !m_printable ) return "";
    
    QString str = m_id+" : ";
    str += m_id.split("-").first()+" ";
    /// FIXME if( m_value > 0 ) str += QString::number( m_value )+" "+m_unit+"\n";
    
    return str;
}*/

// ----- Disabled parts (specs/part-disable.md) -----------------------------------

void Component::setDisabled( bool d )
{
    if( d == m_disabled ) return;
    m_disabled = d;
    if( d ){
        setFlag( QGraphicsItem::ItemSendsGeometryChanges, true );   // The tag follows moves
        QGraphicsColorizeEffect* grey = new QGraphicsColorizeEffect();   // The part, its pins and labels
        grey->setColor( QColor( 128, 128, 128 ) );
        grey->setStrength( 1.0 );
        setGraphicsEffect( grey );
        setOpacity( 0.55 );
    }else{
        setGraphicsEffect( nullptr );
        setOpacity( 1.0 );
    }
    updateDisabledTag();
}

void Component::updateDisabledTag()
{
    DisabledBadge* tag = DisabledBadge::of( this );
    if( !m_disabled || !scene() ){ delete tag; return; }
    if( !tag ) tag = new DisabledBadge( this );
    tag->place();
}

// ----- Locked parts (specs/parts-pane.md §10) ----------------------------------

void Component::setLocked( bool l )
{
    if( l == m_locked ) return;
    if( l ) m_lockButtons = acceptedMouseButtons();
    m_locked = l;
    Qt::MouseButtons b = l ? Qt::NoButton : m_lockButtons;   // A click passes through to what is below
    setAcceptedMouseButtons( b );
    m_idLabel->setAcceptedMouseButtons( b );                 // Its labels are not dragged either
    m_valLabel->setAcceptedMouseButtons( b );
    // No hand over a locked part: the canvas's own cursor shows through. Its labels and
    // child items (a Text's text, ...) too; pins and controls (switch buttons) keep theirs
    QList<QGraphicsItem*> items = lockItems();
    if( l ){
        m_lockCursors.clear();
        for( QGraphicsItem* it : items )
        {
            if( it->hasCursor() ) m_lockCursors[it] = it->cursor();
            it->unsetCursor();
        }
    }else{
        for( QGraphicsItem* it : items )                     // Only items that are still its own
            if( m_lockCursors.contains( it ) ) it->setCursor( m_lockCursors.value( it ) );
        if( !m_lockCursors.contains( this ) ) setCursor( Qt::OpenHandCursor );
        m_lockCursors.clear();
    }
    update();
}

QList<QGraphicsItem*> Component::lockItems()
{
    QList<QGraphicsItem*> out = { this, m_idLabel, m_valLabel };
    std::function<void(QGraphicsItem*)> walk = [&]( QGraphicsItem* item ){
        for( QGraphicsItem* c : item->childItems() )
        {
            if( dynamic_cast<Pin*>( c ) || c->type() == QGraphicsProxyWidget::Type ) continue;
            if( !out.contains( c ) ) out.append( c );
            walk( c );
        }
    };
    walk( this );
    return out;
}

bool Component::lockRefused( QString verb )
{
    if( !m_locked || m_hidden ) return false;
    if( Circuit::self() && Circuit::self()->restoring() ) return false;
    Circuit::self()->noteLocked( { idLabel() }, verb );
    return true;
}

void Component::lockedMenu( QGraphicsSceneContextMenuEvent* event )
{
    QMenu menu;
    QAction* unlock = menu.addAction( tr("Unlock")+"\t"+KeyText::native("Ctrl+Alt+Shift+K") );
    QObject::connect( unlock, &QAction::triggered, [=](){
        QList<Component*> parts;
        if( isSelected() )
            for( QGraphicsItem* it : Circuit::self()->selectedItems() )
                if( Component* c = dynamic_cast<Component*>( it ) ) if( c->isLocked() ) parts.append( c );
        if( !parts.contains( this ) ) parts = { this };
        Circuit::self()->lockParts( parts, false );
    });
    QAction* props = menu.addAction( QIcon(":/properties.svg"), tr("Properties") );
    QObject::connect( props, &QAction::triggered, [=](){ slotProperties(); } );
    QAction* show = menu.addAction( tr("Show in Parts pane") );
    QString uid = m_id;
    QObject::connect( show, &QAction::triggered, [uid](){ CircuitWidget::self()->showParts( uid ); } );
    menu.exec( event->screenPos() );
}

// A bool property saved only when it differs from its default
class InspectProp : public BoolProp<Component>
{
    public:
        InspectProp( QString name, QString caption, Component* comp
                   , bool (Component::*getter)(), void (Component::*setter)(bool), bool def=true )
        : BoolProp<Component>( name, caption, "", comp, getter, setter ), m_def( def ){}

        virtual QString toString() override
        { QString v = getValStr(); return ( v == "true" ) == m_def ? "" : v; }
    private:
        bool m_def;
};

void Component::addInspectProps()
{
    if( getPropGroup("Inspect") ) return;
    addPropGroup( { "Inspect", {
new InspectProp("inspectOn", tr("Live inspection")     , this, &Component::inspectOn, &Component::setInspectOn ),
new InspectProp("inspectV" , tr("Show voltage")        , this, &Component::inspectV,  &Component::setInspectV ),
new InspectProp("inspectI" , tr("Show current")        , this, &Component::inspectI,  &Component::setInspectI ),
new InspectProp("inspectVScope", tr("Voltage in mini scope"), this, &Component::inspectVScope, &Component::setInspectVScope, false ),
new InspectProp("inspectIScope", tr("Current in mini scope"), this, &Component::inspectIScope, &Component::setInspectIScope, false ),
new StrProp<Component>("inspectSpan", tr("Mini scope span"), "", this, &Component::inspectSpan, &Component::setInspectSpan ),
    }, groupHidden } );   // Shown as its own tab (InspectTab: a Show / Mini scope grid)
}

void Component::addBomProps()
{
    if( getPropGroup("BOM") ) return;
    addPropGroup( { "BOM", {
new StrProp<Component>("bomMfr"     , tr("Manufacturer"),"", this, &Component::bomMfr,      &Component::setBomMfr ),
new StrProp<Component>("bomMpn"     , tr("MPN")         ,"", this, &Component::bomMpn,      &Component::setBomMpn ),
new StrProp<Component>("bomSupplier", tr("Supplier")    ,"", this, &Component::bomSupplier, &Component::setBomSupplier ),
new StrProp<Component>("bomSpn"     , tr("Supplier PN") ,"", this, &Component::bomSpn,      &Component::setBomSpn ),
new StrProp<Component>("bomNotes"   , tr("Notes")       ,"", this, &Component::bomNotes,    &Component::setBomNotes ),
    }, 0 } );
}

void Component::paintSelected( QPainter* p )
{
    if( m_warning || m_crashed )
    {
        double speed=0, opaci=1;
        if( m_crashed ){
            speed = 0.1; opaci = 0;
            p->fillRect( boundingRect(), QColor(255, 100, 0, 150) );
        }
        else if( m_warning ){
            speed = 0.05; opaci = 0.4;
            p->fillRect( boundingRect(), QColor(200, 200, 0, 150) );
        }
        m_opCount += speed;
        if( m_opCount > 0.6 ) m_opCount = 0.0;
        p->setOpacity( m_opCount+opaci );
    }
    if( isSelected() )
    {
        //pen.setColor( Qt::darkGray);
        //color = Qt::darkGray;
        p->setOpacity( 0.5 );
        p->fillRect( boundingRect(), Qt::darkGray  );
    }
    else if( /*Linker::m_selecComp &&*/ m_linkNumber >= 0 ){ // This Component is linked
        p->setOpacity( 0.3 );
        p->fillRect( boundingRect(), Qt::blue  );
        p->setOpacity( 1 );
        p->drawText( boundingRect(), Qt::AlignCenter, QString::number(m_linkNumber) );
    }
    else if( !m_hidden )
    {
        if( m_isMainComp ){
            p->setOpacity( 0.5 );
            p->fillRect( boundingRect(), Qt::yellow  );
        }
    }
}

void Component::updateLabelColors()   // Theme changed
{
    m_idLabel->setDefaultTextColor( Theme::idLabel() );
    m_valLabel->setDefaultTextColor( Theme::valLabel() );
}

void Component::paint( QPainter* p, const QStyleOptionGraphicsItem*, QWidget* )
{
    QPen pen( Theme::line(), 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin );
    QColor color;

    color = m_color;
    if( color == QColor( Qt::white ) ) color = Theme::body();   // Default body: follows the theme

    //p->drawPath( shape() );
    p->setBrush( color );
    p->setPen( pen );
}
