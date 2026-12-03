/***************************************************************************
 *   Copyright (C) 2026 by Jeroen de Zwart                                 *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QPainter>

#include "jfet.h"
#include "theme.h"
#include "simulator.h"
#include "circuit.h"
#include "itemlibrary.h"
#include "pin.h"

#include "doubleprop.h"
#include "boolprop.h"
#include "stringprop.h"

#define tr(str) simulideTr("Jfet",str)

Component* Jfet::construct( QString type, QString id )
{ return new Jfet( type, id ); }

LibraryItem* Jfet::libraryItem()
{
    return new LibraryItem(
        tr("JFET"),
        "Transistors",
        "jfet.svg",
        "Jfet",
        Jfet::construct);
}

Jfet::Jfet( QString type, QString id )
    : Component( type, id )
    , eJfet( id )
{
    m_area = QRectF(-12, -14, 28, 28 );
    setLabelPos( 18, 0, 0 );

    m_pin.resize(3);
    m_ePin[0] = m_pin[0] = new Pin(  90, QPoint( 8,-16), id+"-Dren", 0, this );
    m_ePin[1] = m_pin[1] = new Pin( 270, QPoint( 8, 16), id+"-Sour", 1, this );
    m_ePin[2] = m_pin[2] = new Pin( 180, QPoint(-16, 8), id+"-Gate", 2, this );

    Simulator::self()->addToUpdateList( this );

    setModel("2N3819");
    keepInitRatings();

    addPropGroup( { tr("Main"), {
        new StrProp<Jfet>("Model", tr("Model"), eJfet::modelNames().join(",")
                         , this, &Jfet::modelStr, &Jfet::setModelStr, 0,"enum" ),

        new BoolProp<Jfet>("P_Channel", tr("P Channel"),""
                          , this, &Jfet::pChannel, &Jfet::setPchannel ),
        new BoolProp<Jfet>("Ratings", tr("Ratings check (gate breakdown from VGS, OVER / OVERVOLT)"),""
                          , this, &Jfet::ratings, &Jfet::setRatingsProp ),
        showStateProp()
    },0} );

    addPropGroup( { tr("Ratings"), {
        new DoubProp<Jfet>("VDS", tr("Drain-Source Voltage (VDS)"), "V"
                          , this, &Jfet::vdsR, &Jfet::setVdsR ),
        new DoubProp<Jfet>("VGS", tr("Reverse Gate Voltage (VGS)"), "V"
                          , this, &Jfet::vgsR, &Jfet::setVgsR ),
        new DoubProp<Jfet>("IG", tr("Forward Gate Current (IG)"), "A"
                          , this, &Jfet::igR, &Jfet::setIgR ),
        new DoubProp<Jfet>("Ptot", tr("Total Power (Ptot)"), "W"
                          , this, &Jfet::ptot, &Jfet::setPtot ),
    },0} );

    addPropGroup( { tr("Electric"), {
        new DoubProp<Jfet>("IDSS", tr("IDSS (at VGS = 0)"),"mA"
                          , this, &Jfet::idss, &Jfet::setIdss ),

        new DoubProp<Jfet>("Vp", tr("Pinch-off Voltage (VGS)"),"V"
                          , this, &Jfet::vp, &Jfet::setVp ),

        new DoubProp<Jfet>("Lambda", tr("Lambda (output slope)"),"1/V"
                          , this, &Jfet::lambda, &Jfet::setLambda ),
    },0} );

    addPropGroup( { tr("Gate"), {
        new DoubProp<Jfet>("SatCurrent", tr("Gate Saturation Current"),"pA"
                          , this, &Jfet::satCur, &Jfet::setSatCur ),

        new DoubProp<Jfet>("EmCoef", tr("Gate Emission Coefficient"),""
                          , this, &Jfet::emCoef, &Jfet::setEmCoef ),

        new DoubProp<Jfet>("BV", tr("Gate Breakdown Voltage (0 = none)"),"V"
                          , this, &Jfet::bv, &Jfet::setBv ),
    },0} );

    addPropGroup( { tr("Capacitance"), {
        new DoubProp<Jfet>("Cgs", tr("Gate-Source Capacitance at 0 V"), "pF"
                          , this, &Jfet::cgs, &Jfet::setCgs ),
        new DoubProp<Jfet>("Cgd", tr("Gate-Drain Capacitance at 0 V"), "pF"
                          , this, &Jfet::cgd, &Jfet::setCgd ),
        new DoubProp<Jfet>("Pb", tr("Gate Junction Potential"), "V"
                          , this, &Jfet::pb, &Jfet::setPb ),
        new DoubProp<Jfet>("Mg", tr("Gate Grading Coefficient"), ""
                          , this, &Jfet::mjg, &Jfet::setMjg )
    },0} );
    enableStates( true );
}
Jfet::~Jfet(){}

void Jfet::initialize()
{
    eJfet::initialize();
    m_region = m_base = regNone;
    m_rat.reset();
    m_vdsMax = m_vdsNow = m_vgrNow = m_igRev = 0;
    clearStates();
}

void Jfet::updateStep()
{
    if( Circuit::self()->animate() ) update();
    if( m_ratings && m_base != regNone ){   // A quiet circuit: the averages still move (as the BJT)
        uint64_t t = Simulator::self()->circTime();
        setRegion( t, m_rat.iAvgAt( t ), m_rat.pAvgAt( t ) );
    }
    if( m_changed ) voltChanged(); // A property changed: solve again (m_changed cleared at eJfet::voltChanged)
}

void Jfet::voltChanged()
{
    eJfet::voltChanged();
    if( m_stateLog || m_ratings ) Simulator::self()->addToSettled( this );   // Region from this step's final values
}

// Operating region once a step has converged (docs/PART_STATES.md), as the MOSFET's. P channel:
// polarities reversed. Vov = VGS - Vp is the gate drive above pinch-off:
//   OFF     VGS beyond pinch-off: no drain current
//   ACTIVE  amplifying (the FET's "saturation" region): VDS > Vov, ID set by VGS
//   OHMIC   a resistor set by VGS: VDS < Vov
// Each boundary has a hysteresis (0.05 V) so the state does not flicker on it.
void Jfet::stepSettled()
{
    double vgs = m_ePin[2]->isConnected() ? m_ePin[2]->getVoltage()-m_ePin[1]->getVoltage() : 0;
    double vds = m_ePin[0]->getVoltage()-m_ePin[1]->getVoltage();
    if( m_pChannel ){ vgs = -vgs; vds = -vds; }
    vds = qAbs( vds );
    double vov = vgs-m_vto;

    region_t r = m_base;
    if( r == regNone ) r = ( vov <= 0.025 ) ? regOff : ( vds < vov ) ? regOhmic : regActive;
    else if( r == regOff ){ if( vov > 0.05 ) r = ( vds < vov ) ? regOhmic : regActive; }
    else if( vov < 0 ) r = regOff;
    else if( r == regActive ){ if( vds < vov-0.05 ) r = regOhmic; }
    else if( vds > vov+0.05 ) r = regActive;
    m_base = r;

    uint64_t t = Simulator::self()->circTime();
    if( m_ratings ){
        auto I = []( Pin* p ){ double i = p->hasTrueCurrent() ? p->trueCurrent() : 0; return std::isnan( i ) ? 0 : i; };
        double vD = m_ePin[0]->getVoltage(), vS = m_ePin[1]->getVoltage(), vG = m_ePin[2]->getVoltage();
        double iD = I( m_pin[0] ), iS = I( m_pin[1] ), iG = I( m_pin[2] );
        double sg = m_pChannel ? -1 : 1;
        m_igRev = qMax( 0.0, -sg*iG );                     // Reverse gate current (breakdown)
        m_rat.sample( t, qMax( 0.0, sg*iG ), qMax( 0.0, vD*iD + vS*iS + vG*iG ) );
        m_vdsNow = vds;
        m_vgrNow = qMax( -sg*( vG-vS ), -sg*( vG-vD ) );  // Reverse on either gate junction
        if( vds > m_vdsMax ) m_vdsMax = vds;
    }
    setRegion( t, m_rat.iAvg, m_rat.pAvg );
}

// The state: OVER > BREAKDOWN > OVERVOLT > the region from the voltages
void Jfet::setRegion( uint64_t t, double igAvg, double pAvg )
{
    (void)t;
    region_t r = m_base;
    if( m_ratings ){
        bool was = ( m_region == regOver );
        bool over = PartRatings::over( igAvg, m_igR, was ) || PartRatings::over( pAvg, m_ptot, was );
        bool brk = ( m_region == regBreak ) ? ( m_igRev > 1e-6 ) : ( m_igRev > 1e-5 );
        double fv = ( m_region == regOverV ) ? 0.98 : 1;
        bool overV = ( m_vdsR > 0 && m_vdsNow > fv*m_vdsR ) || ( m_vgsR > 0 && m_vgrNow > fv*m_vgsR );
        if     ( over  ) r = regOver;
        else if( brk   ) r = regBreak;
        else if( overV ) r = regOverV;
    }
    if( r == m_region ) return;
    m_region = r;
    if     ( r == regOff    ) reportState("OFF",    stOff );
    else if( r == regActive ) reportState("ACTIVE", stOn );
    else if( r == regOhmic  ) reportState("OHMIC",  stWait );
    else if( r == regOverV  ) reportState("OVERVOLT",  stFault );
    else if( r == regBreak  ) reportState("BREAKDOWN", stFault );
    else                      reportState("OVER",      stFault );
}

double Jfet::igAvg() { return m_rat.iAvgAt( Simulator::self()->circTime() ); }
double Jfet::pAvg()  { return m_rat.pAvgAt( Simulator::self()->circTime() ); }

void Jfet::setRatingsProp( bool on )
{
    if( on == m_ratings ) return;
    setRatings( on );
    m_region = regNone;
}

// Ratings and the check at their defaults (the model's values, off) are not saved
QString Jfet::toString()
{
    QString item = "\n<item ";
    for( propGroup pg : m_propGroups )
    {
        if( pg.name == "Board" && !Circuit::self()->getBoard() ) continue;   // As CompBase::toString
        for( ComProperty* prop : pg.propList )
        {
            QString n = prop->name();
            if( ( n == "Ratings" && !m_ratings )
             || ( n == "VDS"  && m_vdsR == modelRating( 0 ) )
             || ( n == "VGS"  && m_vgsR == modelRating( 1 ) )
             || ( n == "IG"   && m_igR  == modelRating( 2 ) )
             || ( n == "Ptot" && m_ptot == modelRating( 3 ) ) ) continue;
            QString val = prop->toString();
            if( val.isEmpty() ) continue;
            item += n+"=\""+val+"\" ";
        }
    }
    item += "/>\n";
    return item;
}

void Jfet::setModelStr( QString model )
{
    eJfet::setModel( model );
    update();
}

void Jfet::setPchannel( bool p )
{
    if( p != m_pChannel ) m_model = "Custom";
    m_pChannel = p;
    m_changed = true;
    update();
}

void Jfet::paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w )
{
    Component::paint( p, o, w );

    bool on = Circuit::self()->animate() && ( m_region == regActive || m_region == regOhmic );
    p->setBrush( on ? QColor( Qt::yellow ) : Theme::body() );
    p->drawEllipse( m_area );

    p->drawLine( 0,-8, 8,-8 );   // Drain
    p->drawLine( 8,-8, 8,-12 );
    p->drawLine( 0, 8, 8, 8 );   // Source
    p->drawLine( 8, 8, 8, 12 );
    p->drawLine(-12, 8, 0, 8 );  // Gate

    p->setBrush( Theme::line() );
    if( m_pChannel ){            // Arrow out of the channel
        QPointF pts[3] = { QPointF(-6, 8 ), QPointF(-2, 6 ), QPointF(-2, 10 ) };
        p->drawPolygon( pts, 3 );
    }else{                       // Arrow into the channel
        QPointF pts[3] = { QPointF(-1, 8 ), QPointF(-5, 6 ), QPointF(-5, 10 ) };
        p->drawPolygon( pts, 3 );
    }
    QPen pen( Theme::line(), 2.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin );
    p->setPen( pen );
    p->drawLine( 0,-11, 0, 11 ); // Channel

    Component::paintSelected( p );
}

void Jfet::simState( StateIO& s )
{
    eJfet::simState( s );
    s.io( m_region );
    if( m_ratings ){      // Only then: keyframes of circuits without the check are unchanged
        s.io( m_base );
        s.io( m_rat.iNow ); s.io( m_rat.pNow ); s.io( m_rat.iAvg ); s.io( m_rat.pAvg );
        s.io( m_rat.lastT ); s.io( m_rat.peakT ); s.io( m_rat.peaked );
        s.io( m_vdsMax ); s.io( m_vdsNow ); s.io( m_vgrNow ); s.io( m_igRev );
    }
}
