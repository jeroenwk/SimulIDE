/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <math.h>

#include <QApplication>
#include <QPainter>

#include <QDebug>
#include <QSet>

#include "keyboardcontroller.h"
#include "pin.h"
#include "appfonts.h"
#include "theme.h"
#include "bus.h"
#include "node.h"
#include "lachannel.h"
#include "connector.h"
#include "connectorline.h"
#include "circuit.h"
#include "simulator.h"
#include "subcircuit.h"
#include "e-node.h"
#include "tunnel.h"

// Pin label sizes in the parts were chosen for Ubuntu Mono (0.5 em wide). JetBrains Mono is
// 0.6 em wide: scale by 5/6 so labels keep their width inside packages (min 4 px)
static int labelPixelSize( int size )
{
    int px = qMax( 4, qRound( size*5/6.0 ) );
    static QSet<int> logged;
    if( !logged.contains( size ) ){ logged.insert( size ); qDebug() << "[Fonts] pin label" << size << "px ->" << px << "px"; }
    return px;
}

Pin::Pin( int angle, const QPoint pos, QString id, int index, Component* parent, int length )
   : QGraphicsItem( parent )
   , ePin( id, index )
   , m_label( parent )
{
    m_area = QRect(-3, -3, 11, 6);

    m_component = parent;
    m_pinState = undef_state;
    m_pinType  = pinNormal;

    m_blocked = false;
    m_isBus   = false;
    m_unused  = false;
    m_animate = false;
    m_warning = false;
    
    m_dataCannel = NULL;
    my_connector = NULL;
    m_conPin     = NULL;
    m_angle      = angle;
    m_space = 0;
    m_Hflip = 1;
    m_Vflip = 1;
    m_overScore = -1;
    
    m_color[0] = Qt::black;
    m_color[1] = QColor( 100, 100, 250 );
    m_color[2] = QColor( 0, 0, 180 );;
    m_color[3] = QColor( 60, 120, 60 );
    m_color[4] = QColor( 0, 0, 180 );
    m_color[5] = QColor( 180, 0, 0 );
    m_color[6] = QColor( 100, 100, 250 );
    m_color[7] = QColor( 250, 120, 0 );

    QFont font;
    font.setFamily( AppFonts::mono() );
    font.setPixelSize( labelPixelSize( 7 ) );
    font.setStretch( 100 );
    font.setLetterSpacing( QFont::PercentageSpacing, 100 );
#ifndef Q_OS_UNIX
    font.setLetterSpacing( QFont::PercentageSpacing, 87 );
    //font.setStretch( 99 );
#endif
    m_label.setFont( font );
    m_label.setText("");
    m_label.setBrush( Theme::icText() );    // Default: pin names inside an IC

    /// setObjectName( id );
    setConnector( NULL );
    setPos( pos );
    setRotation( 180-angle );
    Pin::setLength( length );
    setCursor( Qt::CrossCursor );
    setFlag( QGraphicsItem::ItemStacksBehindParent, true );
    setFlag( QGraphicsItem::ItemIsSelectable, false );

    Circuit::self()->addPin( this, id );

    m_component->addSignalPin( this );
}
Pin::~Pin()
{
    Circuit::self()->remPin( m_id );
}

void Pin::connectorRemoved()
{
    setConnector( NULL );
    if( !Circuit::self()->undoRedo() ) m_component->pinMessage( 1 ); // Used by node to remove
    /// m_component->remSignalPin( this ); after conn removed it can't auto-connect again
}

void Pin::setUnused( bool unused )
{
    m_unused = unused;
    if( unused ) setCursor( Qt::ArrowCursor );
    else         setCursor( Qt::CrossCursor );
    update();
}

void Pin::registerPinsW( eNode* enode, int n )     // Called by component, calls conPin
{
    if( m_blocked || m_cut ) return;                 // Cut: a disabled part's pin joins no node
    m_blocked = true;

    if( !m_isBus ) ePin::setEnode( enode );
    if( m_conPin ) m_conPin->registerEnode( enode, n ); // Call pin at other side of Connector

    m_blocked = false;
}

void Pin::registerEnode( eNode* enode, int n )     // Called by m_conPin
{
    if( m_blocked || m_cut ) return;
    m_blocked = true;

    if( !m_isBus )
    {
        ePin::setEnode( enode );
        n = m_index;
    }
    m_component->registerEnode( enode, n );
    if( m_dataCannel ) m_dataCannel->registerEnode( enode, n );

    m_blocked = false;
}

void  Pin::setConnector( Connector* connector )
{
    my_connector = connector;
    m_warning = false;

    if( my_connector )
    {
        setCursor( Qt::ArrowCursor );
        if( m_isBus ) my_connector->setIsBus( true );
    }else{
        m_conPin = NULL;
        setCursor( Qt::CrossCursor );
    }
}

void Pin::removeConnector()
{
    if( my_connector ) Circuit::self()->removeConnector( my_connector );
    setConnector( NULL );
}

Pin* Pin::connectPin( bool connect )      // Auto-Connect
{
    Pin* _pin = NULL;
    QList<QGraphicsItem*> list = this->collidingItems();
    while( !list.isEmpty() )
    {
        QGraphicsItem* it = list.takeLast();
        if( it->type() == 65536+3 )          // Pin found
        {
            Pin* pin =  qgraphicsitem_cast<Pin*>( it );

            if( pin->parentItem() == this->parentItem() ) continue;
            if( fabs(scenePos().x()-pin->scenePos().x()) > 3 ) continue;
            if( fabs(scenePos().y()-pin->scenePos().y()) > 3 ) continue;
            if( m_isBus != pin->isBus() ) continue; // Only connect Bus to Bus
            if( pin->connector() ) continue;
            if( pin->unused() ) continue;
            if( !connect && pin->pinType() < pinSocket
              && pin->isVisible() && !pin->isObscuredBy( m_component ) ) _pin = pin;
            if( connect )
            {
                Circuit::self()->newconnector( this, true );
                Circuit::self()->closeconnector( pin, true );
            }
            break;
        }
        else if( connect && (it->type() == UserType+2) ) // ConnectorLine
        {
            ConnectorLine* line =  qgraphicsitem_cast<ConnectorLine*>( it );
            if( m_isBus != line->connector()->isBus() ) continue;
            Circuit::self()->newconnector( this );
            line->connectToWire( QPoint( scenePos().x(), scenePos().y()) );
            break;
        }
    }
    return _pin;
}

void Pin::isMoved()
{
    if( my_connector ) my_connector->updateConRoute( this, scenePos() );
    else if( this->isVisible() && !my_connector )
    {                                       // Auto-Connect
        if( !Circuit::self()->isBusy()
         && (QApplication::queryKeyboardModifiers() == Qt::ShiftModifier) )
            connectPin( true );
    }
    setLabelPos();
}

void Pin::flip( int h, int v )
{
    m_Hflip = h;
    m_Vflip = v;
    setLabelPos();
}

void Pin::mousePressEvent( QGraphicsSceneMouseEvent* event )
{
    if( m_unused ) return;
    
    if( event->button() == Qt::LeftButton ) // Start/Close Connector
    {
        if( my_connector ) event->ignore();
        else{
            if( Circuit::self()->is_constarted() )
            {
                Connector* con = Circuit::self()->getNewConnector();
                if( con->isBus() != m_isBus ) // Avoid connect Bus with no-Bus
                { event->ignore(); return; }
            }
            event->accept();
            if( Circuit::self()->is_constarted() ) Circuit::self()->closeconnector( this, true );
            else                                   Circuit::self()->newconnector( this, true );
}   }   }

// The way the pin faces, from its rotation: the pin's tip is its local origin and its
// body runs along local +x, towards the component
QString Pin::side()
{
    QPointF out = mapToScene( QPointF( 0, 0 ) ) - mapToScene( QPointF( 1, 0 ) );
    if( qAbs( out.x() ) >= qAbs( out.y() ) ) return out.x() > 0 ? "right" : "left";
    return out.y() > 0 ? "down" : "up";
}

void Pin::setLabelText( QString label, bool over )
{
    label = label.simplified();
    m_labelText = label;
    m_overScore = -1;
    if( over && label.startsWith("!")) // Draw overscore
    {
        if( !m_inverted ) m_overScore = 1; // label.indexOf("!");
        label.remove( 0, 1 );// replace("!","");
    }
    /// Hack: if ItemStacksBehindParent then overscore does not paint
    setFlag( QGraphicsItem::ItemStacksBehindParent, m_overScore == -1 );
    m_label.setText( label );
    setLabelPos();
}

void Pin::setSpace( double s )
{
    m_space = s;
    setLabelPos();
}

void Pin::setLabelPos()
{
    if( m_labelText.isEmpty() ) return;

    QFontMetrics fm( m_label.font() );

    double xlabelpos = pos().x();
    double ylabelpos = pos().y();
    m_labelheight = (fm.height()+1)/2;
    m_labelWidth  = fm.width(m_label.text());
    double space  = m_space ? m_space : (( m_labelheight < 4 ) ? 2 : m_labelheight/2);
    double offset = m_length + space;

    if( m_angle == 0 )         // Right side
    {
        m_label.setRotation( 0 );
        if( m_Hflip == -1 ) xlabelpos -= offset;
        else                xlabelpos -= m_labelWidth+offset;
        if( m_Vflip == -1 ) ylabelpos += m_labelheight;
        else                ylabelpos -= m_labelheight;
    }
    else if( m_angle == 90 )   // Top
    {
        m_label.setRotation(m_angle);
        if( m_Hflip == -1 ) xlabelpos -= m_labelheight;
        else                xlabelpos += m_labelheight;
        if( m_Vflip == -1 ) ylabelpos += m_labelWidth+offset;
        else                ylabelpos += offset;
    }
    else if( m_angle == 180 )  // Left
    {
        m_label.setRotation( 0 );
        if( m_Hflip == -1 ) xlabelpos += m_labelWidth+offset;
        else                xlabelpos += offset;
        if( m_Vflip == -1 ) ylabelpos += m_labelheight;
        else                ylabelpos -= m_labelheight;
    }
    else if( m_angle == 270 )  // Bottom
    {
        m_label.setRotation( m_angle );
        if( m_Hflip == -1 ) xlabelpos += m_labelheight;
        else                xlabelpos -= m_labelheight;
        if( m_Vflip == -1 ) ylabelpos -= m_labelWidth+offset;
        else                ylabelpos -= offset;
    }
    m_label.setPos( xlabelpos, ylabelpos );
    m_label.setTransform( QTransform::fromScale( m_Hflip, m_Vflip ) );
    update();
}

void Pin::setLabelColor( QColor color )
{
    // Black = default text, light yellow = default IC text: both follow the theme
    if     ( color == QColor(   0,   0,   0 ) ) m_labelTheme = 1;
    else if( color == QColor( 250, 250, 200 ) ) m_labelTheme = 2;
    else                                        m_labelTheme = 0;
    m_label.setBrush( QBrush( labelColor( color ) ) );
}

QColor Pin::labelColor( QColor own )
{
    if( m_labelTheme == 1 ) return Theme::text();
    if( m_labelTheme == 2 ) return Theme::icText();
    return own;
}

void Pin::updateLabelColor()   // Theme changed
{
    if( m_labelTheme ) m_label.setBrush( QBrush( labelColor( QColor() ) ) );
}

void Pin::setFontSize( int size )
{
    QFont font = m_label.font();
    font.setPixelSize( labelPixelSize( size ) );
    m_label.setFont( font );
}

void Pin::setPinAngle( int angle )
{
    m_angle= angle;
    setRotation( 180-angle );
}

void Pin::setY( qreal y )
{
    QGraphicsItem::setY( y );
    isMoved();
}

void Pin::moveBy( int dx, int dy )
{
    m_label.moveBy( dx, dy );
    QGraphicsItem::moveBy( dx, dy );
}

void Pin::setLength( int length )
{
    if( length < 1 ) length = 1;
    m_length = length;
    int aLength = 11;
    if( length == 1 ) aLength = 6;
    m_area = QRect(-3, -3, aLength, 6);
    setLabelPos();
}

void Pin::setIsBus( bool bus )
{
    if( m_isBus == bus ) return;
    m_isBus = bus;
    
    if( my_connector ) my_connector->setIsBus( true );
    if( m_conPin ) m_conPin->setIsBus( true );
    
    if( bus ) m_component->pinMessage( 2 );         // Propagate Is Bus (Node)

    update();
}

void Pin::setVisible( bool visible )
{
    m_label.setVisible( visible );
    QGraphicsItem::setVisible( visible );
}

void Pin::warning( bool w )
{
    m_warning = w;
    if     (  m_warning ) Simulator::self()->addToUpdateList( this );
    else if( !m_animate ) Simulator::self()->remFromUpdateList( this );
    update();
}

void Pin::animate( bool an )
{
    if( m_unused || m_isBus ) return;
    m_animate = an;

    if     (  m_animate ) Simulator::self()->addToUpdateList( this );
    else if( !m_warning ) Simulator::self()->remFromUpdateList( this );

    if( !Simulator::self()->isRunning() ) updateStep();
    else                                  update();
}

void Pin::updateStep()
{
    if( m_unused ) return;
    update();
}

void Pin::paint( QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget )
{
    if( !isVisible() ) return;

    /*QPen pen0( m_color[0], 0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin );
    painter->setPen(pen0);
    painter->setBrush( Qt::red );
    painter->drawRect( boundingRect() );*/

    if( m_warning )
    {
        static double opaci = 0.3;
        static double speed = 0.05;
        if( Simulator::self()->isRunning() ) m_opCount += speed;
        else                                 m_opCount = 0.65;

        painter->setOpacity( m_opCount+opaci );
        if( m_opCount > 0.7 ) m_opCount = 0.0;

        painter->fillRect( QRect(-4, -4, m_length+4, 8 ), QColor(200, 100, 0, 240) );
    }

    if( m_overScore > -1 )
    {
        qreal x = m_length+2.5;
        qreal y = -m_labelheight+1;
        qreal width = m_labelWidth-1;
        if( m_angle == 0 ) y = -y; // Right

        QPen pen( m_label.brush().color(), 0.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin );
        painter->setPen( pen );
        painter->drawLine( QPointF( x, y ), QPointF( x+width, y ) );
    }
    QPen pen( Theme::line(), 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin );

    if     ( m_unused  ) pen.setColor( QColor( 75, 120, 170 ));
    else if( m_isBus   ) pen.setColor( Qt::darkGreen );
    else if( m_animate ) pen.setColor( Theme::pinState( m_pinState, m_color[0] == QColor( Qt::black ) ? Theme::line() : m_color[0] ) );

    bool ring = false;               // Keyboard input: selected pin, pins to wire
    KeyboardController::pinLook_t look = KeyboardController::self()->pinLook( this, &ring );
    if( look == KeyboardController::lookHighlight ) pen.setColor( Theme::highlight() );
    else if( look == KeyboardController::lookAccent ){
        pen.setColor( Theme::pinAccent() );
        pen.setWidthF( 3.6 );
    }
    painter->setPen(pen);
    if( m_length > 1 ) painter->drawLine( QPointF(0, 0), QPointF( m_length-0.7, 0) );
    else               painter->drawLine( QPointF(-0.01, 0 ), QPointF( 0.03, 0 ) );

    if( ring )                       // The "from" pin of a wire to make: a ring at its tip
    {
        painter->save();
        painter->setPen( QPen( Theme::highlight(), 1 ) );
        painter->setBrush( Qt::NoBrush );
        painter->drawEllipse( QPointF( 0, 0 ), 3, 3 );
        painter->restore();
    }

    if( m_inverted )
    {
        painter->setBrush( Qt::white );
        QPen pen = painter->pen();
        pen.setWidthF( 1.8 );
        painter->setPen(pen);
        QRectF rect( 3.5,-2.2, 4.4, 4.4 );
        painter->drawEllipse(rect);
    }
    if( !m_unused && m_animate )
    {
        pen.setWidthF( 1.5 );
        painter->setPen(pen);
        if( m_pinState >= input_low ) // Draw Input arrow
        {
            painter->drawLine( 2, 0, 0, 2);
            painter->drawLine( 0,-2, 2, 0);
        }else{
            if( m_pinState >= out_low ) // Draw lower half Output arrow
            painter->drawLine( 0, 0, 2, 2);
            if( m_pinState >= driven_low )
            painter->drawLine( 2,-2, 0, 0);// Draw upper half Output arrow
        }
}   }

double Pin::getCurrent()   // Into the component (A)
{
    // A subcircuit's pin is the pin of a Tunnel of it, which stamps nothing: the current into
    // the subcircuit through it is what the parts inside draw from its node (create-circuit
    // #500), through their own stamps (so the pins of a nested subcircuit, 0 A, add nothing).
    // Everything inside has an id that starts with the subcircuit's prefix ("7@"), including
    // ePins that are not Pins (a MuxAnalog's switch resistors). Two pins of it on one net
    // both give the net's total: the split between them is not defined
    eNode* node = getEnode();
    if( !node || !m_component || hasTrueCurrent() ) return ePin::getCurrent();
    // Triggers on a current call this at every step: the ePins to sum only change with the
    // node's ePin list (a new simulation start), so they are looked up then, not per call
    if( node != m_curNode || node->epinsGen() != m_curGen ) buildCurrentPins( node );

    double current = ( m_curMode == 2 ) ? 0 : ePin::getCurrent();
    for( ePin* e : m_curPins ) current += e->ePin::getCurrent();
    return current;
}

void Pin::buildCurrentPins( eNode* node )
{
    m_curNode = node;
    m_curGen  = node->epinsGen();
    m_curPins.clear();
    SubCircuit* sub = dynamic_cast<SubCircuit*>( m_component->parentItem() );
    if( !sub || !sub->getPinTunnels().contains( (Tunnel*)m_component ) )
    {
        // A part that loads or drives its pin's node through internal elements (a VCO's input
        // resistance, its Norton outputs: create-circuit #655) adds their ePins' currents: they
        // are the part's own (id "<uid>-ePinN"), on this node, and not one of its Pins
        m_curMode = 1;
        QString prefix = m_component->getUid()+"-ePin";
        for( ePin* e : node->getEpins() )
            if( e != this && e->getId().startsWith( prefix ) && !dynamic_cast<Pin*>( e ) )
                m_curPins.append( e );
        qDebug() << "[pincur]" << m_id << "own + internal ePins:" << m_curPins.size()
                 << "of" << node->getEpins().size() << "on its node, layout" << m_curGen;
        return;
    }
    QString prefix = sub->innerPrefix();
    if( prefix.isEmpty() ){ m_curMode = 3; qDebug() << "[pincur]" << m_id << "subcircuit pin, no prefix: own current"; return; }

    m_curMode = 2;
    for( ePin* e : node->getEpins() )
        if( e != this && e->getId().startsWith( prefix ) ) m_curPins.append( e );
    qDebug() << "[pincur]" << m_id << "subcircuit pin: inner ePins" << m_curPins.size()
             << "of" << node->getEpins().size() << "on its node, layout" << m_curGen;
}
