/***************************************************************************
 *   Copyright (C) 2016 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QPainter>

#include "mosfet.h"
#include "theme.h"
#include "simulator.h"
#include "circuit.h"
#include "itemlibrary.h"
#include "iopin.h"
#include "e-diode.h"
#include "e-node.h"
#include "circuitwidget.h"

#include "doubleprop.h"
#include "boolprop.h"
#include "stringprop.h"
#include <QDebug>

#define tr(str) simulideTr("Mosfet",str)

Component* Mosfet::construct( QString type, QString id )
{ return new Mosfet( type, id ); }

LibraryItem* Mosfet::libraryItem()
{
    return new LibraryItem(
        tr("Mosfet"),
        "Transistors",
        "mosfet.png",
        "Mosfet",
        Mosfet::construct);
}

Mosfet::Mosfet( QString type, QString id )
      : Component( type, id )
      , eMosfet( id )
{
    m_area = QRectF(-12, -14, 28, 28 );
    setLabelPos( 18, 0, 0 );

    m_pin.resize(3);
    m_ePin[0] = m_pin[0] = new Pin(  90, QPoint(8,-16), id+"-Dren", 0, this );
    m_ePin[1] = m_pin[1] = new Pin( 270, QPoint(8, 16), id+"-Sour", 1, this );
    m_ePin[2] = m_pin[2] = new IoPin( 180, QPoint(-16, 0), id+"-Gate", 0, this, input );
    
    Simulator::self()->addToUpdateList( this );

    addPropGroup( { tr("Main"), {
        new StrProp<Mosfet>("Model", tr("Model"), eMosfet::modelNames().join(",")
                           , this, &Mosfet::model, &Mosfet::setModelStr, 0,"enum" ),

        new BoolProp<Mosfet>("P_Channel", tr("P Channel"),""
                                , this, &Mosfet::pChannel, &Mosfet::setPchannel ),

        new BoolProp<Mosfet>("Depletion", tr("Depletion"),""
                            , this, &Mosfet::depletion, &Mosfet::setDepletion ),
            },0} );

            addPropGroup( { tr("Electric"), {
        new DoubProp<Mosfet>("RDSon"    , tr("RDSon"),"Ω"
                            , this, &Mosfet::rdson, &Mosfet::setRDSon),

        new DoubProp<Mosfet>("Threshold", tr("Threshold"),"V"
                            , this, &Mosfet::threshold, &Mosfet::setThreshold ),
        new BoolProp<Mosfet>("Ratings", tr("Ratings check (body diode and avalanche, OVER / PEAK / OVERVOLT)"),""
                            , this, &Mosfet::ratings, &Mosfet::setRatings ),
        showStateProp()
    },0} );

    addPropGroup( { tr("Ratings"), {
        new DoubProp<Mosfet>("VDS", tr("Drain-Source Voltage (VDSS, 0 = not checked)"), "V"
                            , this, &Mosfet::vdsR, &Mosfet::setVdsR ),
        new DoubProp<Mosfet>("VGS", tr("Gate-Source Voltage (±VGS, 0 = not checked)"), "V"
                            , this, &Mosfet::vgsR, &Mosfet::setVgsR ),
        new DoubProp<Mosfet>("ID", tr("Continuous Drain Current (0 = not checked)"), "A"
                            , this, &Mosfet::idR, &Mosfet::setIdR ),
        new DoubProp<Mosfet>("IDM", tr("Pulsed Drain Current (0 = 4 × ID)"), "A"
                            , this, &Mosfet::idmR, &Mosfet::setIdmR ),
        new DoubProp<Mosfet>("Ptot", tr("Total Power (0 = not checked)"), "W"
                            , this, &Mosfet::ptot, &Mosfet::setPtot ),
    },0} );

    addPropGroup( { tr("Capacitance"), {
        new DoubProp<Mosfet>("Cgs", tr("Gate-Source Capacitance"), "pF"
                          , this, &Mosfet::cgs, &Mosfet::setCgs ),
        new DoubProp<Mosfet>("Cgd", tr("Gate-Drain Capacitance"), "pF"
                          , this, &Mosfet::cgd, &Mosfet::setCgd )
    },0} );
    enableStates( true );
}
Mosfet::~Mosfet(){ makeBody( false ); }

void Mosfet::initialize()
{
    eMosfet::initialize();
    m_region = m_base = regNone;
    m_rat.reset();
    m_vdsMax = m_vdsNow = m_vgsNow = m_bodyNow = 0;
    clearStates();
}

void Mosfet::updateStep()
{
    if( Circuit::self()->animate() ) update();
    if( m_ratings && m_base != regNone ){   // A quiet circuit: the averages still move (as the BJT)
        uint64_t t = Simulator::self()->circTime();
        setRegion( t, m_rat.iAvgAt( t ), m_rat.pAvgAt( t ) );
    }

    if( !m_changed ) return;
    m_changed = false;

    updateValues();
    voltChanged();
}

void Mosfet::voltChanged()
{
    eMosfet::voltChanged();
    if( m_stateLog || m_ratings ) Simulator::self()->addToSettled( this );   // Region from this step's final values
}

// Operating region, taken once a time step has converged (docs/PART_STATES.md). P channel:
// polarities reversed. Vov = VGS - Vth is the gate drive above the model's turn-on voltage
// (negative Vth for depletion / JFET-like parts):
//   OFF     VGS below the turn-on voltage (pinch-off for depletion): no drain current
//   ACTIVE  amplifying (the "saturation" region of a FET): VDS > Vov, ID set by VGS
//   OHMIC   fully on, a resistor (RDSon): VDS < Vov. Same amber as a saturated BJT: a switch that is on
// Each boundary has a hysteresis (0.05 V) so the state does not flicker on it.
void Mosfet::stepSettled()
{
    double vgs = m_ePin[2]->isConnected() ? m_ePin[2]->getVoltage()-m_ePin[1]->getVoltage() : 0;
    double vds = m_ePin[0]->getVoltage()-m_ePin[1]->getVoltage();
    if( m_Pchannel ){ vgs = -vgs; vds = -vds; }
    double vov = vgs-m_Gth;

    region_t r = m_base;
    if( r == regNone ) r = ( vov <= 0.025 ) ? regOff : ( vds < vov ) ? regOhmic : regActive;
    else if( r == regOff ){ if( vov > 0.05 ) r = ( vds < vov ) ? regOhmic : regActive; }
    else if( vov < 0 ) r = regOff;
    else if( r == regActive ){ if( vds < vov-0.05 ) r = regOhmic; }
    else if( vds > vov+0.05 ) r = regActive;
    m_base = r;

    uint64_t t = Simulator::self()->circTime();
    if( m_ratings ){
        double vD = m_ePin[0]->getVoltage(), vS = m_ePin[1]->getVoltage();
        double vG = m_ePin[2]->isConnected() ? m_ePin[2]->getVoltage() : vS;
        double iCh = channel( vG-vS, vD-vS );                                    // Channel, into D
        m_bodyNow = bodyCurrent();
        double iD = iCh - ( m_Pchannel ? -m_bodyNow : m_bodyNow );               // Total into the drain
        m_rat.sample( t, qFabs( iD ), qMax( 0.0, ( vD-vS )*iD ) );               // Power into the part
        m_vdsNow = vds;
        m_vgsNow = qFabs( vgs );
        if( vds > m_vdsMax ) m_vdsMax = vds;
    }
    setRegion( t, m_rat.iAvg, m_rat.pAvg );
}

// The state: PEAK > OVER > AVALANCHE > OVERVOLT > the region from the voltages
void Mosfet::setRegion( uint64_t t, double idAvg, double pAvg )
{
    region_t r = m_base;
    if( m_ratings ){
        double idm = ( m_idmR > 0 ) ? m_idmR : 4*m_idR;                  // [INFERRED] IDM = 4 x ID
        bool peaked = m_rat.peak( t, idm );
        bool was = ( m_region == regOver );
        bool over = PartRatings::over( idAvg, m_idR, was ) || PartRatings::over( pAvg, m_ptot, was );
        bool aval = ( m_region == regAval ) ? ( m_bodyNow < -1e-6 ) : ( m_bodyNow < -1e-5 );   // Reverse
        double fv = ( m_region == regOverV ) ? 0.98 : 1;
        bool overV = ( m_vdsR > 0 && m_vdsNow > fv*m_vdsR ) || ( m_vgsR > 0 && m_vgsNow > fv*m_vgsR );

        if     ( peaked ) r = regPeak;
        else if( over   ) r = regOver;
        else if( aval   ) r = regAval;
        else if( overV  ) r = regOverV;
    }
    if( r == m_region ) return;
    m_region = r;
    if     ( r == regOff    ) reportState("OFF",    stOff );
    else if( r == regActive ) reportState("ACTIVE", stOn );
    else if( r == regOhmic  ) reportState("OHMIC",  stWait );
    else if( r == regOverV  ) reportState("OVERVOLT",  stFault );
    else if( r == regAval   ) reportState("AVALANCHE", stFault );
    else if( r == regOver   ) reportState("OVER",      stFault );
    else                      reportState("PEAK",      stFault );
}

double Mosfet::idAvg() { return m_rat.iAvgAt( Simulator::self()->circTime() ); }
double Mosfet::pAvg()  { return m_rat.pAvgAt( Simulator::self()->circTime() ); }

double Mosfet::bodyCurrent()
{
    if( !m_body || !m_body->getEpin(0)->getEnode() ) return 0;
    return m_body->junctionCurrent();            // Anode -> cathode: source -> drain (N channel)
}

// ---- Ratings check (specs/saturation-and-fet-ratings.md § 4) -----------------------------------
void Mosfet::setRatings( bool on )
{
    if( on == m_ratings ) return;
    if( Simulator::self()->isRunning() ) CircuitWidget::self()->powerCircOff();   // The body diode
    m_ratings = on;
    makeBody( on );
    m_region = regNone;
}

void Mosfet::setVdsR( double v )
{
    m_vdsR = v > 0 ? v : 0;
    bodyData();
}

// Body diode: IS 0.1 nA, n 1.5 [INFERRED: a power MOSFET's body diode, about 0.77 V at 40 mA and
// 0.9 V at 1 A], breaking down at 1.2 x VDSS [INFERRED, as the BJT's VCEO: avalanche lies some
// 10-30 % above the rating]
void Mosfet::bodyData()
{
    if( !m_body ) return;
    diodeData_t d = { 0.1, 1.5, ( m_vdsR > 0 ) ? 1.2*m_vdsR : 0, 0.01, 0, 0 };
    m_body->setModelData( d );
}

void Mosfet::makeBody( bool on )
{
    if( on == ( m_body != nullptr ) ) return;
    if( on ){
        m_body = new eDiode( m_elmId+"-body" );
        m_body->setNumEpins( 2 );
        bodyData();
    }else{
        delete m_body->getEpin( 0 );
        delete m_body->getEpin( 1 );
        delete m_body;
        m_body = nullptr;
    }
}

void Mosfet::stamp()
{
    if( m_body ){
        eNode* nD = m_pin[0]->getEnode();
        eNode* nS = m_pin[1]->getEnode();
        m_body->getEpin( 0 )->setEnode( m_Pchannel ? nD : nS );   // Anode
        m_body->getEpin( 1 )->setEnode( m_Pchannel ? nS : nD );   // Cathode
    }
    eMosfet::stamp();
}

// Ratings and the check at their defaults are not saved: a circuit saved before the Ratings check
// saves byte-identical
QString Mosfet::toString()
{
    static const double init[5] = { 0, 20, 0, 0, 0 };    // A new part's (Custom)
    const double* r = ( m_model == "Custom" ) ? init : m_ratDef;
    QString item = "\n<item ";
    for( propGroup pg : m_propGroups )
    {
        if( pg.name == "Board" && !Circuit::self()->getBoard() ) continue;   // As CompBase::toString
        for( ComProperty* prop : pg.propList )
        {
            QString n = prop->name();
            if( ( n == "Model"   && m_model == "Custom" )   // Circuits from before the model list
             || ( n == "Ratings" && !m_ratings )
             || ( n == "VDS"  && m_vdsR == r[0] )
             || ( n == "VGS"  && m_vgsR == r[1] )
             || ( n == "ID"   && m_idR  == r[2] )
             || ( n == "IDM"  && m_idmR == r[3] )
             || ( n == "Ptot" && m_ptot == r[4] ) ) continue;
            QString val = prop->toString();
            if( val.isEmpty() ) continue;
            item += n+"=\""+val+"\" ";
        }
    }
    item += "/>\n";
    return item;
}

// A named model (resources/data/mosfets.model, specs/saturation-and-fet-ratings.md § 4.1);
// "Custom" keeps the values, as the BJT's
void Mosfet::setModelStr( QString model )
{
    mosfetData_t d;
    if( !eMosfet::modelData( model, &d ) ){
        if( model != "Custom" ) qWarning() << "[Mosfet]" << m_elmId << "unknown model" << model << ": kept as Custom";
        m_model = "Custom";
        return;
    }
    m_applying = true;
    m_model = model;
    m_Pchannel  = d.pChannel;
    m_depletion = false;
    setRDSon( d.rdson );
    setThreshold( d.vth );
    setCgs( d.cgs );
    setCgd( d.cgd );
    m_vdsR = d.vds; m_vgsR = d.vgs; m_idR = d.id; m_idmR = d.idm; m_ptot = d.ptot;
    m_ratDef[0] = d.vds; m_ratDef[1] = d.vgs; m_ratDef[2] = d.id; m_ratDef[3] = d.idm; m_ratDef[4] = d.ptot;
    bodyData();
    m_applying = false;
    m_changed = true;
    update();
}

void Mosfet::setPchannel( bool p )
{
    if( p != m_Pchannel ) toCustom("P_Channel");
    m_Pchannel = p;
    m_changed = true;
    update();
}
void Mosfet::setDepletion( bool d )
{
    if( d != m_depletion ) toCustom("Depletion");
    m_depletion = d;
    m_changed = true;
    update();
}

void Mosfet::paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w )
{
    Component::paint( p, o, w);
    
    if( Circuit::self()->animate() && m_gateV > 0 )  p->setBrush( Qt::yellow );
    else                                             p->setBrush( Theme::body() );

    p->drawEllipse( m_area );
    
    p->drawLine(-12, 0,-4, 0 );
    p->drawLine( -4,-8,-4, 8 );
    
    p->drawLine( 0,-7, 8,-7 );
    p->drawLine( 0, 0, 8, 0 );
    p->drawLine( 0, 7, 8, 7 );
    
    p->drawLine( 8,-12, 8,-7 );
    p->drawLine( 8, 12, 8, 0 );
    
    p->setBrush( Theme::line() );
    if( m_Pchannel )
    {
         QPointF points[3] = {
         QPointF( 7, 0 ),
         QPointF( 3,-2 ),
         QPointF( 3, 2 ) };
         p->drawPolygon( points, 3 );
    } else {
        QPointF points[3] = {
        QPointF( 1, 0 ),
        QPointF( 5,-2 ),
        QPointF( 5, 2 )     };
        p->drawPolygon( points, 3 );
    }
    if( m_depletion || m_threshold < 0 )    // a negative Threshold is a depletion part (#425)
    {
        QPen pen(Theme::line(), 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p->setPen( pen );
        p->drawLine( 0,-9, 0, 9 );
    } else {
        p->drawLine( 0,-9, 0,-5 );
        p->drawLine( 0,-2, 0, 2 );
        p->drawLine( 0, 5, 0, 9 );
    }
    Component::paintSelected( p );
}

void Mosfet::simState( StateIO& s )
{
    eMosfet::simState( s );
    s.io( m_region );
    if( m_ratings ){      // Only then: keyframes of circuits without the check are unchanged
        s.io( m_base );
        s.io( m_rat.iNow ); s.io( m_rat.pNow ); s.io( m_rat.iAvg ); s.io( m_rat.pAvg );
        s.io( m_rat.lastT ); s.io( m_rat.peakT ); s.io( m_rat.peaked );
        s.io( m_vdsMax ); s.io( m_vdsNow ); s.io( m_vgsNow ); s.io( m_bodyNow );
    }
}
