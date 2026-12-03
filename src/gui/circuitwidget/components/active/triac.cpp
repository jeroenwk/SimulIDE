/***************************************************************************
 *   Copyright (C) 2022 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QPainter>
//#include <QDebug>
#include <QtMath>
#include <cmath>

#include "triac.h"
#include "theme.h"
#include "itemlibrary.h"
#include "simulator.h"
#include "circuit.h"
#include "e-diode.h"
#include "e-node.h"
#include "pin.h"

#include "doubleprop.h"
#include "boolprop.h"
#include "stringprop.h"
#include "circuitwidget.h"
#include "e-pin.h"

#define tr(str) simulideTr("Triac",str)

Component* Triac::construct( QString type, QString id )
{ return new Triac( type, id ); }

LibraryItem* Triac::libraryItem()
{
    return new LibraryItem(
        tr("Triac"),
        "Rectifiers",
        "triac.png",
        "Triac",
        Triac::construct );
}

Triac::Triac( QString type, QString id )
     : Component( type, id )
     , eElement( id )
{
    m_area =  QRectF(-10,-16, 20, 32 );
    setLabelPos(-12,-30, 0 );

    m_holdCurr = 0.0082;
    m_trigCurr = 0.01;
    m_gateRes  = 100;
    m_junction = false;
    m_gateEnode = nullptr;
    m_gd1 = m_gd2 = nullptr;
    m_ratings = false;
    m_itRms = 4; m_itsm = 25; m_igm = 2; m_vdrm = 600;   // BT136-600 [DOC: Philips 1997, p. 1]
    m_level = -1;

    // Pin0--|--ePin0--diode1--ePin1--midEnode--ePin4--resistor--Pin1
    //       |--ePin3--diode2--ePin2--|                         |
    // Pin2-----------------------------------resistGa--ePin5---|
    m_pin.resize( 3 );
    m_pin[0] = new Pin( 180, QPoint(-16, 0 ), id+"-lPin", 0, this);
    m_pin[1] = new Pin( 0,   QPoint( 16, 0 ), id+"-rPin", 1, this);
    m_pin[2] = new Pin( 0,   QPoint( 16, 12 ), id+"-gPin", 2, this);
    m_pin[2]->setPinAngle(-26 );
    m_pin[2]->setLength( 10 );

    setNumEpins( 6 );

    m_diode1 = new eDiode( id+"-dio1" );
    m_diode1->setEpin( 0, m_ePin[0] );
    m_diode1->setEpin( 1, m_ePin[1] );
    m_diode1->setModel( "Diode Default" );

    m_diode2 = new eDiode( id+"-dio2" );
    m_diode2->setEpin( 0, m_ePin[2] );
    m_diode2->setEpin( 1, m_ePin[3] );
    m_diode2->setModel( "Diode Default" );

    m_resistor = new eResistor( m_elmId+"-resistor");
    m_resistor->setEpin( 0, m_ePin[4] );
    m_resistor->setEpin( 1, m_pin[1] );

    m_resistGa = new eResistor( m_elmId+"-gateRes");
    m_resistGa->setEpin( 0, m_pin[2] );
    m_resistGa->setEpin( 1, m_ePin[5] );

    Simulator::self()->addToUpdateList( this );

    if( !Circuit::fromDoc() ){      // A new part: the junction gate (a file without Gate: Resistor)
        m_junction = true;
        makeGate( true );
        m_gateRes = 1;              // [INFERRED] 2 A through the gate at about 3 V (VGM 5 V)
    }

    addPropGroup( { tr("Main"), {
        new StrProp<Triac>("Gate", tr("Gate"), "Junction,Resistor"
                          , this, &Triac::gateStr, &Triac::setGateStr, 0, "enum" ),

        new DoubProp<Triac>("GateRes", tr("Gate Resistance"), "Ω"
                           , this, &Triac::gateRes, &Triac::setGateRes ),

        new DoubProp<Triac>("TrigCurr", tr("Trigger Current"), "mA"
                           , this, &Triac::trigCurr, &Triac::setTrigCurr ),

        new DoubProp<Triac>("HoldCurr", tr("Holding Current"), "mA"
                           , this, &Triac::holdCurr, &Triac::setHoldCurr ),

        new BoolProp<Triac>("Ratings", tr("Ratings check (OVER / SURGE / GATE OVER / OVERVOLT)"), ""
                           , this, &Triac::ratings, &Triac::setRatings ),
        showStateProp()
    },0} );

    addPropGroup( { tr("Ratings"), {
        new DoubProp<Triac>("ITrms", tr("RMS On-State Current (IT(RMS))"), "A"
                           , this, &Triac::itRms, &Triac::setItRms ),
        new DoubProp<Triac>("ITSM", tr("Peak On-State Current (ITSM)"), "A"
                           , this, &Triac::itsm, &Triac::setItsm ),
        new DoubProp<Triac>("IGM", tr("Peak Gate Current (IGM)"), "A"
                           , this, &Triac::igm, &Triac::setIgm ),
        new DoubProp<Triac>("VDRM", tr("Off-State Voltage (VDRM)"), "V"
                           , this, &Triac::vdrm, &Triac::setVdrm ),
    },0} );
    enableStates( true );
}
Triac::~Triac()
{
    delete m_diode1;
    delete m_diode2;
    delete m_resistor;
    delete m_resistGa;
    makeGate( false );
}

// The junction gate: GateRes from the gate pin to an inner node, and from there two diodes in
// anti-parallel to MT1 (a gate conducts in both quadrants), n = 2, IS = 13 nA: 0.70 V at 10 mA
// [INFERRED from VGT 0.7 V typ at IGT 5-30 mA, Philips BT136 1997 p. 2]
void Triac::makeGate( bool junction )
{
    if( junction == ( m_gd1 != nullptr ) ) return;
    if( junction ){
        m_gd1 = new eDiode( m_elmId+"-gdio1" );
        m_gd2 = new eDiode( m_elmId+"-gdio2" );
        for( eDiode* d : { m_gd1, m_gd2 } ){
            d->setNumEpins( 2 );
            d->setModel( "Diode Default" );   // n = 2
            d->setSatCur( 13e-9 );
        }
    }else{
        for( eDiode* d : { m_gd1, m_gd2 } ){
            delete d->getEpin( 0 );
            delete d->getEpin( 1 );
            delete d;
        }
        m_gd1 = m_gd2 = nullptr;
    }
}

void Triac::setGateStr( QString g )
{
    bool junction = ( g == "Junction" );
    if( junction == m_junction ) return;
    if( Simulator::self()->isRunning() ) CircuitWidget::self()->powerCircOff();   // Other elements
    m_junction = junction;
    makeGate( junction );
}

void Triac::initialize()
{
    clearStates();
    m_midEnode = new eNode( m_elmId+"-mideNode");
    m_gateEnode = m_junction ? new eNode( m_elmId+"-gateNode") : nullptr;
    m_iNow = m_igNow = m_vNow = m_i2Now = m_i2Avg = 0;
    m_lastT = m_surgeT = m_gateT = 0;
    m_surged = m_gateOver = m_over = m_overV = false;
    m_level = -1;
}

void Triac::stamp()
{
    m_state = false;

    eNode* nodeT2 = m_pin[0]->getEnode();
    eNode* nodeT1 = m_pin[1]->getEnode();
    eNode* nodeG = m_pin[2]->getEnode();

    m_diode1->getEpin(0)->setEnode( nodeT2 );
    m_diode1->getEpin(1)->setEnode( m_midEnode );

    m_diode2->getEpin(0)->setEnode( m_midEnode );
    m_diode2->getEpin(1)->setEnode( nodeT2 );

    m_resistor->getEpin(0)->setEnode( m_midEnode );
    if( m_junction ){
        m_resistGa->getEpin(1)->setEnode( m_gateEnode );
        m_gd1->getEpin(0)->setEnode( m_gateEnode );
        m_gd1->getEpin(1)->setEnode( nodeT1 );
        m_gd2->getEpin(0)->setEnode( nodeT1 );
        m_gd2->getEpin(1)->setEnode( m_gateEnode );
    }
    else m_resistGa->getEpin(1)->setEnode( nodeT1 );

    if( nodeT2 ) nodeT2->addToNoLinList( this );
    if( nodeT1 ) nodeT1->addToNoLinList( this );
    if( nodeG ) nodeG->addToNoLinList( this );

    m_resistor->setRes( 10e5 );
    m_resistGa->setRes( m_gateRes );
}

#define RAT_TAU   100e9   // ps: the r.m.s. low-pass (as the diode's IF(AV))
#define RAT_HOLD  100e9   // ps: SURGE / GATE OVER shown this long after the last peak

static inline double lowPass( double now, double avg, uint64_t t0, uint64_t t )
{
    if( t <= t0 ) return avg;
    double x = (double)(t - t0)*( 1/RAT_TAU );
    double k = ( x < 0.01 ) ? x : 1-std::exp( -x );
    return avg + ( now - avg )*k;
}

double Triac::mainCurrent() { return m_resistor->current(); }
double Triac::gateCurrent() { return m_resistGa->current(); }
double Triac::itRmsNow()
{
    return std::sqrt( lowPass( m_i2Now, m_i2Avg, m_lastT, Simulator::self()->circTime() ) );
}

void Triac::updateStep()
{
    if( m_ratings && Simulator::self()->isRunning() ){   // A quiet circuit: the average still moves
        uint64_t t = Simulator::self()->circTime();
        checkRatings( t, lowPass( m_i2Now, m_i2Avg, m_lastT, t ) );
    }
    if( !m_changed ) return;
    m_changed = false;

    m_resistGa->setRes( m_gateRes );
    voltChanged();
}

void Triac::voltChanged()
{
    Simulator::self()->addToSettled( this );   // Latch state from this step's final values
    double current1 = m_resistor->current();
    double currentG = m_resistGa->current();

    // Junction gate: turning on follows the iterations, turning off waits for the step's solution
    // (stepSettled), as the SCR does (create-circuit #497). The gate current now moves between
    // iterations (a diode), and a triac that also turned off inside them flipped its main path on
    // and off against a diac firing into its gate: Duncan fig. 43.4 stopped converging
    if( m_junction ){
        if( !m_state && qFabs( currentG ) > m_trigCurr ){
            m_state = true;
            m_resistor->setRes( 0.01 );
        }
        return;
    }
    bool state = m_state;
//qDebug() << "Triac::voltChanged"<<current1 <<currentG;
    if( qFabs(current1) < m_holdCurr ) state = false; /// Mingw needs qFabs
    if( qFabs(currentG) > m_trigCurr ) state = true;

    if( m_state != state )
    {
        m_state = state;
        double res = state ? 0.01 : 10e5;
        m_resistor->setRes( res );
    }
}

// Part state (docs/PART_STATES.md): ON = conducting (amber, like a switch that is on), else OFF.
// m_state alone means "triggered": with gate current it stays set while the part blocks (reverse
// half-cycle, zero crossing), so ON also needs a main current above 10 % of the holding current
void Triac::stepSettled()
{
    if( m_junction && m_state && qFabs( m_resistor->current() ) < m_holdCurr
                   && qFabs( m_resistGa->current() ) <= m_trigCurr )   // Let go by this step's solution
    {
        m_state = false;
        m_resistor->setRes( 10e5 );
        Simulator::self()->addEvent( 0, this );   // Solves the circuit with it off (runEvent: nothing)
    }
    if( m_ratings ){
        uint64_t t = Simulator::self()->circTime();
        m_i2Avg = lowPass( m_i2Now, m_i2Avg, m_lastT, t );   // What was held since the last step
        m_lastT = t;
        m_iNow  = qFabs( m_resistor->current() );
        m_igNow = qFabs( m_resistGa->current() );
        m_vNow  = qFabs( m_pin[0]->getVoltage()-m_pin[1]->getVoltage() );
        m_i2Now = m_iNow*m_iNow;
        checkRatings( t, m_i2Avg );
        if( m_level > 0 ) return;
    }
    if( m_state && qFabs( m_resistor->current() ) > 0.1*m_holdCurr ) reportState("ON",  stWait );
    else                                    reportState("OFF", stOff );
}

// Ratings states: SURGE > GATE OVER > OVER > OVERVOLT; flags only, the part goes on as before
void Triac::checkRatings( uint64_t t, double i2Avg )
{
    if( m_iNow > m_itsm ){ m_surged = true; m_surgeT = t; }
    else if( m_surged && t - m_surgeT > RAT_HOLD ) m_surged = false;
    if( m_igNow > m_igm ){ m_gateOver = true; m_gateT = t; }
    else if( m_gateOver && t - m_gateT > RAT_HOLD ) m_gateOver = false;
    m_over  = i2Avg > ( m_over ? 0.9025 : 1 )*m_itRms*m_itRms;   // Back below 95 %
    m_overV = m_vNow > ( m_overV ? 0.98 : 1 )*m_vdrm;

    int l = m_surged ? 4 : m_gateOver ? 3 : m_over ? 2 : m_overV ? 1 : -1;
    if( l == m_level ) return;
    m_level = l;
    if     ( l == 4 ) reportState("SURGE",     stFault );
    else if( l == 3 ) reportState("GATE OVER", stFault );
    else if( l == 2 ) reportState("OVER",      stFault );
    else if( l == 1 ) reportState("OVERVOLT",  stFault );
    else if( m_state && m_iNow > 0.1*m_holdCurr ) reportState("ON",  stWait );   // Back to normal
    else                                          reportState("OFF", stOff );
}

// The gate model and the ratings at their defaults are not saved: circuits saved before them
// save byte-identical (no Gate attribute = Resistor)
QString Triac::toString()
{
    QString item = "\n<item ";
    for( propGroup pg : m_propGroups )
    {
        if( pg.name == "Board" && !Circuit::self()->getBoard() ) continue;   // As CompBase::toString
        for( ComProperty* prop : pg.propList )
        {
            QString n = prop->name();
            if( ( n == "Gate"    && !m_junction )
             || ( n == "Ratings" && !m_ratings )
             || ( n == "ITrms"   && m_itRms == 4 )
             || ( n == "ITSM"    && m_itsm  == 25 )
             || ( n == "IGM"     && m_igm   == 2 )
             || ( n == "VDRM"    && m_vdrm  == 600 ) ) continue;
            QString val = prop->toString();
            if( val.isEmpty() ) continue;
            item += n+"=\""+val+"\" ";
        }
    }
    item += "/>\n";
    return item;
}

void Triac::paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w )
{
    Component::paint( p, o, w );

    p->setBrush( Theme::line() );

 static const QPointF points1[3] = {
       QPointF(-7,-8  ),
       QPointF( 8, 0 ),
       QPointF( 8,-15 )          };
   p->drawPolygon( points1, 3 );

 static const QPointF points2[3] = {
        QPointF( 7, 8  ),
        QPointF(-8, 15 ),
        QPointF(-8, 0  )          };
    p->drawPolygon( points2, 3 );

    QPen pen = p->pen();
    pen.setWidth(3);
    p->setPen(pen);

    p->drawLine(-8,-16,-8, 16 );
    p->drawLine( 8,-16, 8, 16 );

    Component::paintSelected( p );
}

void Triac::simState( StateIO& s )
{
    eElement::simState( s );
    s.io( m_gateRes );
    s.io( m_trigCurr );
    s.io( m_holdCurr );
    s.io( m_state );
    if( m_ratings ){      // Only then: keyframes of circuits without the check are unchanged
        s.io( m_iNow ); s.io( m_igNow ); s.io( m_vNow ); s.io( m_i2Now ); s.io( m_i2Avg );
        s.io( m_lastT ); s.io( m_surgeT ); s.io( m_gateT );
        s.io( m_surged ); s.io( m_gateOver ); s.io( m_over ); s.io( m_overV ); s.io( m_level );
    }
}
