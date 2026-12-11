/***************************************************************************
 *   Copyright (C) 2018 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QPainter>

#include "elcapacitor.h"
#include "itemlibrary.h"
#include "simulator.h"
#include "e-pin.h"
#include "pin.h"

#define tr(str) simulideTr("elCapacitor",str)

Component* elCapacitor::construct( QString type, QString id )
{ return new elCapacitor( type, id ); }

LibraryItem* elCapacitor::libraryItem()
{
    return new LibraryItem(
        tr("Electrolytic Capacitor"),
        "Reactive",
        "elcapacitor.png",
        "elCapacitor",
        elCapacitor::construct);
}

elCapacitor::elCapacitor( QString type, QString id )
           : CapacitorBase( type, id )
{
    Simulator::self()->addToUpdateList( this );

    m_pin[0]->setLength( 9 );           // + lead ends at the open plate's outer edge (round cap included),
    m_pin[1]->setLength( 11 );          // − lead runs into the filled plate

    m_area = QRectF(-13,-9, 26, 18 );   // Room for the "+" mark left of the + plate
}
elCapacitor::~elCapacitor(){}

void elCapacitor::updateStep()
{
    CapacitorBase::updateStep();

    double volt = m_ePin[0]->getVoltage() - m_ePin[1]->getVoltage();
    // Reversed: below -0.1 V. A real electrolytic takes a few hundred mV backwards; the old
    // -1 uV limit flagged numerical drift of a discharged capacitor (e.g. -0.5 mV)
    bool crashed = ( volt < -0.1 );
    if( crashed || (crashed != m_crashed) )
    {
        m_crashed = crashed;
        update();
}   }

void elCapacitor::paint( QPainter* p, const QStyleOptionGraphicsItem* option, QWidget* widget )
{
    Component::paint( p, option, widget );

    // IEC-style symbol: + plate an open rectangle, − plate a filled one, "+" mark by the + plate
    QPen pen = p->pen();
    pen.setWidthF( 1 );
    pen.setJoinStyle( Qt::MiterJoin );
    p->setPen( pen );
    QPen base = pen;

    setPlatePen( p, 0 );                // + plate (pin 0), coloured by node potential while shown
    p->setBrush( Qt::NoBrush );
    p->drawLine( QPointF(-12.5,-6.5 ), QPointF(-9.5,-6.5 ) ); // "+" mark, 2.5 clear of the plate
    p->drawLine( QPointF(-11,-8 ), QPointF(-11,-5 ) );
    QPen border = p->pen();
    border.setWidthF( 2 );              // Outline centred on the rect: outer edge x -7..-1, y -8.5..8.5
    p->setPen( border );
    p->drawRect( QRectF(-6,-7.5, 4, 15 ) );

    p->setPen( base );
    setPlatePen( p, 1 );                // − plate (pin 1)
    p->setBrush( p->pen().color() );
    p->drawRect( QRectF( 1.5,-8, 4, 16 ) );   // Outer edge x 1..6 (a solid plate looks heavier), y -8.5..8.5: as the + plate

    Component::paintSelected( p );
}

void elCapacitor::simState( StateIO& s )
{
    CapacitorBase::simState( s );
}
