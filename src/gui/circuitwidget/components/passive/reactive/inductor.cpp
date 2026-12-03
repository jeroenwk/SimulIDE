/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QPainter>
#include <QDebug>
#include <math.h>

#include "inductor.h"
#include "itemlibrary.h"
#include "chargeview.h"
#include "pin.h"
#include "circuit.h"
#include "statelog.h"

#include "doubleprop.h"

#define tr(str) simulideTr("Inductor",str)

Component* Inductor::construct( QString type, QString id )
{ return new Inductor( type, id ); }

LibraryItem* Inductor::libraryItem()
{
    return new LibraryItem(
        tr("Inductor"),
        "Reactive",
        "inductor.png",
        "Inductor",
        Inductor::construct);
}

Inductor::Inductor( QString type, QString id )
        : Reactive( type, id )
        , m_cp( id+"-Cp" )
{
    m_cp.setPins( [this](){ return std::make_pair( (ePin*)m_pin[0], (ePin*)m_pin[1] ); } );
    m_cp.setMj( 0 );

    m_area = QRectF(-10,-6, 20, 12 );

    m_pin[0]->setLength( 4 );
    m_pin[1]->setLength( 4 );

    m_value = m_inductance = 1; // H

    addPropGroup( { tr("Main"), {
        new DoubProp<Inductor>("Inductance", tr("Inductance"), "H"
                              , this, &Inductor::value, &Inductor::setValue ),

        new DoubProp<Inductor>("Resistance", tr("Resistance"), "µΩ"
                              , this, &Inductor::resist , &Inductor::setResist ),

        new DoubProp<Inductor>("Cp", tr("Parallel Capacitance (0 = none)"), "pF"
                              , this, &Inductor::cp, &Inductor::setCp ),

        new DoubProp<Inductor>("InitVolt", tr("Initial Current"), "A"
                              , this, &Inductor::initCurr, &Inductor::setInitCurr ),

        new DoubProp<Inductor>("MaxCurrent", tr("Rated Current (0 = not set)"), "A"
                              , this, &Inductor::maxCurrent, &Inductor::setMaxCurrent ),

        new DoubProp<Inductor>("CurrentScale", tr("Current gauge 100 % at (0 = circuit)"), "A"
                              , this, &Inductor::currentScale, &Inductor::setCurrentScale ),

        new DoubProp<Inductor>("ReaStep", tr("Reactive Step"), "ns"
                              ,this, &Inductor::reaStep , &Inductor::setReaStep, 0 )
    },0 } );

    addPropGroup( { tr("Saturation"), {
        new DoubProp<Inductor>("Isat", tr("Saturation Current (0 = none)"), "A"
                              , this, &Inductor::isat, &Inductor::setIsat ),
        new DoubProp<Inductor>("SatDrop", tr("Inductance Drop at Isat"), "%"
                              , this, &Inductor::satDrop, &Inductor::setSatDrop ),
        new DoubProp<Inductor>("SatFloor", tr("Inductance Left in Saturation"), "%"
                              , this, &Inductor::satFloor, &Inductor::setSatFloor ),
    },0 } );

    m_currentScale = 0;
    m_maxCurrent   = 0;

    setShowProp("Inductance");
    setPropStr("Inductance", "1");

    m_gauge = new ChargeGauge( this, this );
    m_gauge->setVisible( false );
}
Inductor::~Inductor(){}

void Inductor::setCurrentValue( double c )
{
    m_inductance = c;
    m_lStamped = c;           // Saturation: re-evaluated at the next reactive step
    m_changed = true;
}

// ---- Saturation (specs/saturation-and-fet-ratings.md § 2) ------------------------------------
//   L(i) = L0 ( f + (1-f)/(1 + (|i|/I1)^4) ),  L(Isat) = L0 (1-d)
void Inductor::setIsat( double a )
{
    m_isat = ( a > 0 ) ? a : 0;
    if( m_isat > 0 ) enableStates( true );   // Only then: a part without it reports nothing
    satParams();
    m_changed = true;
}

void Inductor::setSatDrop( double p )
{
    m_satDrop = p/100;
    satParams();
}

void Inductor::setSatFloor( double p )
{
    m_satFloor = p/100;
    satParams();
}

void Inductor::satParams()
{
    if( m_satFloor < 0 ) m_satFloor = 0;
    if( m_satFloor > 0.9 ) m_satFloor = 0.9;
    double dMax = 0.999*( 1-m_satFloor );
    if( m_satDrop <= 0 || m_satDrop >= dMax ){
        double d = ( m_satDrop <= 0 ) ? 0.001 : dMax;
        qWarning() << "[Inductor]" << m_elmId << "SatDrop" << m_satDrop*100 << "% out of range: set to" << d*100;
        m_satDrop = d;
    }
    double x = ( 1-m_satFloor )/( 1-m_satDrop-m_satFloor ) - 1;
    m_i1 = ( m_isat > 0 ) ? m_isat/pow( x, 0.25 ) : 0;
}

double Inductor::lAt( double i )
{
    if( m_isat <= 0 ) return m_inductance;
    double r = qAbs( i )/m_i1;
    r *= r;
    return m_inductance*( m_satFloor + ( 1-m_satFloor )/( 1+r*r ) );
}

double Inductor::updtCurr()
{
    double cur = m_curSource - m_volt*m_admit;   // Backward Euler: holds the coil's current
    if( m_isat <= 0 ) return cur;

    double i = qAbs( cur );
    double l = lAt( i );                          // Lagged one reactive step
    if( qAbs( l-m_lStamped ) > 0.01*m_lStamped ){ // Re-stamp only on a 1 % change
        m_lStamped = l;
        eResistor::setRes( l/m_tStep );
    }
    int reg = m_satReg;
    if     ( i > m_isat )      reg = 1;
    else if( i < 0.95*m_isat ) reg = 0;           // Hysteresis
    else if( reg < 0 )         reg = 0;
    if( reg != m_satReg ){
        m_satReg = reg;
        if( reg ) reportState("SATURATED", stWait );
        else      reportState("LINEAR",    stOn );
    }
    return cur;
}

void Inductor::initialize()
{
    Reactive::initialize();
    m_satReg = -1;
    if( m_stateLog ) clearStates();
}

void Inductor::stamp()
{
    m_lStamped = lAt( m_InitCurr );
    Reactive::stamp();
}

QString Inductor::toString()
{
    QString item = "\n<item ";
    for( propGroup pg : m_propGroups )
    {
        if( pg.name == "Board" && !Circuit::self()->getBoard() ) continue;   // As CompBase::toString
        for( ComProperty* prop : pg.propList )
        {
            QString n = prop->name();
            if( ( n == "Isat"     && m_isat == 0 )
             || ( n == "SatDrop"  && qAbs( m_satDrop-0.2 ) < 1e-9 )
             || ( n == "SatFloor" && qAbs( m_satFloor-0.1 ) < 1e-9 ) ) continue;
            QString val = prop->toString();
            if( val.isEmpty() ) continue;
            item += n+"=\""+val+"\" ";
        }
    }
    item += "/>\n";
    return item;
}

void Inductor::setCurrentScale( double a )
{
    m_currentScale = ( a > 0 ) ? a : 0;
    if( currentShown() ) m_gauge->refresh();
    update();
}

void Inductor::setMaxCurrent( double a )
{
    m_maxCurrent = ( a > 0 ) ? a : 0;
    if( currentShown() ) m_gauge->refresh();    // The gauge draws a snapshot
    update();
}

void Inductor::updateStep()
{
    m_shownCurr = ChargeView::cleanAmps( indCurr() );   // Colour of this frame
    m_shownRef  = currentRef();
    Reactive::updateStep();                 // Repaints the part (coil colour)
    if( currentShown() ) m_gauge->refresh();
    else if( m_gauge->isVisible() ) m_gauge->setVisible( false );
}

bool Inductor::currentShown( bool active )
{
    if( active && !ChargeView::self()->active() ) return false;
    if( dynamic_cast<Component*>( parentItem() ) ) return false;   // Inside a part: the relay's coil
    return m_pin[0]->isConnected() && m_pin[1]->isConnected();
}

void Inductor::chargeDisplayChanged()
{
    m_shownCurr = ChargeView::cleanAmps( indCurr() );
    m_shownRef  = currentRef();
    if( currentShown() ) m_gauge->refresh();
    else                 m_gauge->setVisible( false );
    update();
}

double Inductor::currentRef()
{
    if( m_currentScale > 0 ) return m_currentScale;
    return ChargeView::self()->iref();
}

double Inductor::currentLevel()
{
    double ref = currentRef();
    if( ref <= 0 ) return 0;
    return qAbs( ChargeView::cleanAmps( indCurr() ) )/ref;
}

QStringList Inductor::currentFlags()
{
    QStringList flags;
    if( m_maxCurrent > 0 && qAbs( indCurr() ) > m_maxCurrent ) flags << "overcurrent";
    if( currentLevel() > 1 )                                    flags << "overflow";
    return flags;
}

bool Inductor::gaugeWarn()
{
    return m_maxCurrent > 0 && qAbs( indCurr() ) > m_maxCurrent;
}

double Inductor::gaugeTick()
{
    double ref = currentRef();
    if( m_maxCurrent > 0 && ref > 0 && m_maxCurrent < ref ) return m_maxCurrent/ref;
    return -1;
}

QString Inductor::gaugeText( int mode )
{
    double i = indCurr();
    QString pct = ChargeView::pctStr( currentLevel(), ChargeView::cleanAmps( i ) == 0 );
    if     ( mode == ChargeView::labelVolt    ) return ChargeView::ampStr( i );
    else if( mode == ChargeView::labelPercent ) return pct;
    return ChargeView::ampStr( i )+" · "+pct;
}

void Inductor::paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w )
{
    Component::paint( p, o, w );

    QPen pen = p->pen();
    pen.setWidth( 2 );
    if( currentShown() )                    // Coloured by current: + from pin 0 to pin 1
        pen.setColor( ChargeView::scaleColor( m_shownCurr, m_shownRef ) );   // Last frame
    p->setPen( pen );
    
    p->drawArc( QRectF(-12,-4.5, 10, 10 ),-45*16 , 220*16 );
    p->drawArc( QRectF( -5,-4.5, 10, 10 ), 225*16,-270*16 );
    p->drawArc( QRectF(  2,-4.5, 10, 10 ), 225*16,-220*16 );

    Component::paintSelected( p );
}

void Inductor::simState( StateIO& s )
{
    eReactive::simState( s );
    s.io( m_inductance );
    // Not saved: m_shownCurr, m_shownRef (the coil colour of the last GUI frame)
    s.io( m_currentScale );
    s.io( m_maxCurrent );
    if( m_isat > 0 ){     // Only then: keyframes of coils without saturation are unchanged
        s.io( m_lStamped );
        s.io( m_satReg );
    }
}
