/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QPainter>
#include <QDebug>

#include "rail.h"
#include "simulator.h"
#include "iopin.h"
#include "itemlibrary.h"
#include "pin.h"

#include "doubleprop.h"
#include "boolprop.h"

#define tr(str) simulideTr("Rail",str)

Component* Rail::construct( QString type, QString id )
{ return new Rail( type, id ); }

LibraryItem* Rail::libraryItem()
{
    return new LibraryItem(
        tr("Rail"),
        "Sources",
        "rail.png",
        "Rail",
        Rail::construct );
}

Rail::Rail( QString type, QString id )
    : Component( type, id )
    , eElement( id )
{
    m_rampK = Simulator::RAMP_STEPS;
    setLabelPos(-64,-24 );

    m_area = QRect(-2, -8, 12, 16 );
    m_changed = false;

    m_pin.resize(1);
    m_pin[0] = m_out = new IoPin( 0, QPoint(16,0), id+"-outnod", 0, this, source );

    setRotation( 90 );
    setValLabelPos(-12, 6,-90 ); // x, y, rot
    setLabelPos(-5,-10,-90);

    addPropGroup( { tr("Main"), {
        new DoubProp<Rail>("Voltage", tr("Voltage"), "V"
                          , this, &Rail::volt, &Rail::setVolt ),
        new BoolProp<Rail>("Reference", tr("Reference only (drives nothing)"), ""
                          , this, &Rail::reference, &Rail::setReference )
    }, 0} );

    setShowProp("Voltage");
    setPropStr( "Voltage", "5" );
}
Rail::~Rail() { delete m_out; }

void Rail::setVolt( double v )
{
    Simulator::self()->pauseSim();
    m_volt = v;
    m_rampK = Simulator::RAMP_STEPS;          // a change by hand: the new value at once
    m_out->setOutHighV( m_volt );
    m_out->setOutState( true );
    updtValLabel();
    update();
    Simulator::self()->resumeSim();
}

void Rail::updtValLabel()   // A reference shows "ref" in place of a voltage it doesn't set
{
    if( showProp() != "Voltage" ) return;
    setValLabelText( m_reference ? "ref" : getPropStr("Voltage") );
}

void Rail::setReference( bool r )
{
    if( r == m_reference ) return;
    Simulator::self()->pauseSim();
    m_reference = r;
    m_rampK = Simulator::RAMP_STEPS;
    m_out->setPinMode( r ? input : source );   // Input: high impedance, it only reads its wire
    if( !r ){ m_out->setOutHighV( m_volt ); m_out->setOutState( true ); }
    updtValLabel();
    update();
    Simulator::self()->resumeSim();
}

void Rail::stamp()
{
    if( m_reference ){ m_out->setPinMode( input ); update(); return; }
    startRamp();
    m_out->setOutHighV( m_volt*rampFactor() );
    m_out->setOutState( true );
    update();
}

// Supply ramp (create-circuit sim-coldstart): see Battery::startRamp
void Rail::startRamp()
{
    uint64_t ramp = Simulator::self()->supplyRamp();
    m_rampK = ramp ? 0 : Simulator::RAMP_STEPS;
    if( ramp ){
        qDebug() << "[ramp]" << m_elmId << "from 0 to" << m_volt << "V over" << ramp << "ps";
        Simulator::self()->addEvent( ramp/Simulator::RAMP_STEPS, this );
    }
}
double Rail::rampFactor() { return (double)m_rampK/Simulator::RAMP_STEPS; }

void Rail::runEvent()
{
    if( m_reference ) return;
    if( m_rampK >= Simulator::RAMP_STEPS ) return;
    m_rampK++;
    m_out->setOutHighV( m_volt*rampFactor() );
    m_out->setOutState( true );
    if( m_rampK < Simulator::RAMP_STEPS )
        Simulator::self()->addEvent( Simulator::self()->supplyRamp()/Simulator::RAMP_STEPS, this );
}

QPainterPath Rail::shape() const
{
    QPainterPath path;

    QVector<QPointF> points;

    points << QPointF(-4,-8 )
           << QPointF(-4, 8 )
           << QPointF( 8,  1 )
           << QPointF( 8, -1 );

    path.addPolygon( QPolygonF(points) );
    path.closeSubpath();
    return path;
}

void Rail::paint( QPainter* p, const QStyleOptionGraphicsItem* option, QWidget* widget )
{
    Component::paint( p, option, widget );
    // Reference: a hollow arrow (it reads its wire, drives nothing)
    if( m_reference ) p->setBrush( Qt::NoBrush );
    else              p->setBrush( QColor( 255, 166, 0 ) );
    //p->drawRoundedRect( QRectF( -8, -8, 16, 16 ), 2, 2);
    static const QPointF points[4] = {
        QPointF(-1.5,-6.5 ),
        QPointF(-1.5, 6.5 ),
        QPointF( 9,  1 ),
        QPointF( 9, -1 )            };

    p->drawPolygon(points, 4);

    Component::paintSelected( p );
}

void Rail::simState( StateIO& s )
{
    eElement::simState( s );
    s.io( m_volt );
    s.io( m_rampK );
}
