/***************************************************************************
 *   Copyright (C) 2018 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <math.h>

#include "bjt.h"
#include "theme.h"
#include "itemlibrary.h"
#include "circuitwidget.h"
#include "connector.h"
#include "simulator.h"
#include "circuit.h"
#include "pin.h"

#include "doubleprop.h"
#include "boolprop.h"
#include "stringprop.h"

#define tr(str) simulideTr("BJT",str)

// True terminal currents into the part (NaN before the first solve: 0)
static inline double trueI( Pin* p ){ double i = p->trueCurrent(); return std::isnan( i ) ? 0 : i; }
#define COLLECTOR_I() trueI( m_pin[0] )
#define EMITTER_I()   trueI( m_pin[1] )
#define BASE_I()      trueI( m_pin[2] )

Component* BJT::construct( QString type, QString id )
{ return new BJT( type, id ); }

LibraryItem* BJT::libraryItem()
{
    return new LibraryItem(
        tr("BJT"),
        "Transistors",
        "bjt.png",
        "BJT",
        BJT::construct );
}

BJT::BJT( QString type, QString id )
   : Component( type, id )
   , eBJT( id )
{
    m_area = QRectF( -12, -14, 28, 28 );
    setLabelPos(18, 0, 0);

    m_pin.resize( 3 );
    m_ePin[0] = m_pin[0] = new Pin( 90,  QPoint( 8,-16), id+"-collector", 0, this );
    m_ePin[1] = m_pin[1] = new Pin( 270, QPoint( 8, 16), id+"-emiter"   , 1, this );
    m_ePin[2] = m_pin[2] = new Pin( 180, QPoint(-16, 0), id+"-base"     , 0, this );

    Simulator::self()->addToUpdateList( this );

    addPropGroup( { tr("Main"), {
        new StrProp<BJT>("Model", tr("Model"), eBJT::modelNames().join(",")
                        , this, &BJT::model, &BJT::setModelStr, 0,"enum" ),

        new BoolProp<BJT>("PNP"  , tr("PNP"),""
                         , this, &BJT::pnp , &BJT::setPnp ),

        new DoubProp<BJT>("Gain" , tr("Gain"),""
                         , this, &BJT::gain, &BJT::setGain ),

        new DoubProp<BJT>("Vcrit", tr("Threshold"),"V"
                         , this, &BJT::threshold, &BJT::setThreshold ),

        new DoubProp<BJT>("IS", tr("Saturation Current"),"A"
                         , this, &BJT::satCur, &BJT::setSatCur ),

        new DoubProp<BJT>("VA", tr("Early Voltage (0 = none)"),"V"
                         , this, &BJT::early, &BJT::setEarly ),

        new DoubProp<BJT>("BVceo", tr("C-E Breakdown Voltage (0 = none)"),"V"
                         , this, &BJT::bvceo, &BJT::setBvceo ),

        new DoubProp<BJT>("BVebo", tr("E-B Breakdown Voltage (0 = none)"),"V"
                         , this, &BJT::bvebo, &BJT::setBvebo ),
        new BoolProp<BJT>("Ratings", tr("Ratings check (breakdown from the ratings, OVER / PEAK / OVERVOLT)"),""
                         , this, &BJT::ratings, &BJT::setRatingsProp ),
        showStateProp()
    },0} );

    addPropGroup( { tr("Ratings"), {
        new DoubProp<BJT>("VCEO", tr("Collector-Emitter Voltage (VCEO)"), "V"
                          , this, &BJT::vceoR, &BJT::setVceoR ),
        new DoubProp<BJT>("VEBO", tr("Emitter-Base Voltage (VEBO)"), "V"
                          , this, &BJT::veboR, &BJT::setVeboR ),
        new DoubProp<BJT>("ICmax", tr("Collector Current (IC)"), "A"
                          , this, &BJT::icMax, &BJT::setIcMax ),
        new DoubProp<BJT>("Ptot", tr("Total Power (Ptot)"), "W"
                          , this, &BJT::ptot, &BJT::setPtot ),
    },0} );

    addPropGroup( { tr("Capacitance"), {
        new DoubProp<BJT>("Cje", tr("B-E Capacitance at 0 V"), "pF"
                          , this, &BJT::cje, &BJT::setCje ),
        new DoubProp<BJT>("Vje", tr("B-E Junction Potential"), "V"
                          , this, &BJT::vje, &BJT::setVje ),
        new DoubProp<BJT>("Mje", tr("B-E Grading Coefficient"), ""
                          , this, &BJT::mje, &BJT::setMje ),
        new DoubProp<BJT>("Cjc", tr("B-C Capacitance at 0 V"), "pF"
                          , this, &BJT::cjc, &BJT::setCjc ),
        new DoubProp<BJT>("Vjc", tr("B-C Junction Potential"), "V"
                          , this, &BJT::vjc, &BJT::setVjc ),
        new DoubProp<BJT>("Mjc", tr("B-C Grading Coefficient"), ""
                          , this, &BJT::mjc, &BJT::setMjc )
    },0} );
    enableStates( true );
}
BJT::~BJT(){}

void BJT::initialize()
{
    eBJT::initialize();
    m_region = m_base = regNone;
    m_icNow = m_pNow = m_icAvg = m_pAvg = m_vceMax = m_vceNow = m_vebNow = 0;
    m_lastT = m_peakT = 0;
    m_peaked = false;
    clearStates();
}

void BJT::updateStep()
{
    if( Circuit::self()->animate() ) update();
    if( m_ratings && m_base != regNone ){   // A quiet circuit: the averages still move (as the diode)
        uint64_t t = Simulator::self()->circTime();
        setRegion( t, avgAt( m_icNow, m_icAvg, t ), avgAt( m_pNow, m_pAvg, t ) );
    }
    if( m_changed ) eBJT::voltChanged(); // m_changed cleared at eBJT::voltChanged
}

void BJT::voltChanged()
{
    eBJT::voltChanged();
    if( m_stateLog || m_ratings ) Simulator::self()->addToSettled( this );   // Region from this step's final values
}

void BJT::setRatingsProp( bool on )
{
    if( on == m_ratings ) return;
    setRatings( on );
    m_region = regNone;   // Re-reported at the next step
}

// ---- Ratings check (specs/part-ratings.md § 3) ------------------------------------------------
// |IC| and the power are compared through a first-order low-pass of 100 ms, as the diode's
// IF(AV) (diode.cpp): steps are far shorter, so no exp() per step
#define RAT_TAU  100e9   // ps
#define PEAK_HOLD 100e9  // ps: PEAK shown this long after the last current above 2 x ICmax

inline void BJT::average( uint64_t t )
{
    if( t <= m_lastT ) return;
    double x = (double)(t - m_lastT)*( 1/RAT_TAU );
    double k = ( x < 0.01 ) ? x : 1-std::exp( -x );
    m_icAvg += ( m_icNow - m_icAvg )*k;
    m_pAvg  += ( m_pNow  - m_pAvg  )*k;
    m_lastT = t;
}

double BJT::avgAt( double now, double avg, uint64_t t )
{
    if( t <= m_lastT ) return avg;
    double x = (double)(t - m_lastT)*( 1/RAT_TAU );
    double k = ( x < 0.01 ) ? x : 1-std::exp( -x );
    return avg + ( now - avg )*k;
}

double BJT::icAvg() { return avgAt( m_icNow, m_icAvg, Simulator::self()->circTime() ); }
double BJT::pAvg()  { return avgAt( m_pNow,  m_pAvg,  Simulator::self()->circTime() ); }

// The state: PEAK > OVER > BREAKDOWN > OVERVOLT > the region from the voltages
void BJT::setRegion( uint64_t t, double icAvg, double pAvg )
{
    region_t r = m_base;
    if( m_ratings ){
        if( m_icMax > 0 && m_icNow > 2*m_icMax ){ m_peaked = true; m_peakT = t; }   // [INFERRED] ICM = 2 x IC
        else if( m_peaked && t - m_peakT > PEAK_HOLD ) m_peaked = false;

        double f = ( m_region == regOver ) ? 0.95 : 1;   // Hysteresis
        bool over = ( m_icMax > 0 && icAvg > f*m_icMax ) || ( m_ptot > 0 && pAvg > f*m_ptot );
        double fv = ( m_region == regOverV ) ? 0.98 : 1;
        bool overV = ( m_vceoR > 0 && m_vceNow > fv*m_vceoR ) || ( m_veboR > 0 && m_vebNow > fv*m_veboR );

        if     ( m_peaked ) r = regPeak;
        else if( over     ) r = regOver;
        else if( r == regBreak ) ;
        else if( overV    ) r = regOverV;
    }
    if( r == m_region ) return;
    m_region = r;
    if     ( r == regOff    ) reportState("OFF",    stOff );
    else if( r == regActive ) reportState("ACTIVE", stOn );
    else if( r == regSat    ) reportState("SAT",    stWait );
    else if( r == regBreak  ) reportState("BREAKDOWN", stFault );
    else if( r == regOverV  ) reportState("OVERVOLT",  stFault );
    else if( r == regOver   ) reportState("OVER",      stFault );
    else                      reportState("PEAK",      stFault );
}

// Operating region, taken once a time step has converged (docs/PART_STATES.md). PNP: polarities reversed.
//   OFF     cut-off: VBE below 0.45 V, collector current below ~10 uA at the default threshold
//   ACTIVE  amplifying: IC = gain x IB
//   SAT     saturated, fully on: VCE below 0.2 V (base-collector junction forward biased)
//   BREAKDOWN  C-E avalanche past BVceo, or E-B past BVebo (fault): above 10 uA, back below 1 uA
// Each boundary has a hysteresis (0.05 V on, 0.1 V off) so the state does not flicker on it.
void BJT::stepSettled()
{
    double pnp = m_PNP ? -1 : 1;
    double vB = m_ePin[2]->getVoltage();
    double vE = m_ePin[1]->getVoltage();
    double vC = m_ePin[0]->getVoltage();
    double vbe = pnp*( vB-vE );
    double vce = pnp*( vC-vE );

    region_t r = m_base;
    double ibd = qMax( qFabs( m_bdCurr ), qFabs( m_ebCurr ) ); // BVceo or BVebo: 10 uA on, 1 uA off
    if( ibd > 1e-5 || ( r == regBreak && ibd > 1e-6 ) ) r = regBreak;
    else if( r == regBreak ) r = regNone;
    if( r == regBreak ) ;
    else if( r == regNone ) r = ( vbe < 0.475 ) ? regOff : ( vce < 0.25 ) ? regSat : regActive;
    else if( r == regOff ){ if( vbe > 0.5 ) r = ( vce < 0.2 ) ? regSat : regActive; }
    else if( vbe < 0.45 ) r = regOff;
    else if( r == regActive ){ if( vce < 0.2 ) r = regSat; }
    else if( vce > 0.3 ) r = regActive;
    m_base = r;

    uint64_t t = Simulator::self()->circTime();
    if( m_ratings ){
        average( t );                              // What was held since the last step
        double iC = COLLECTOR_I(), iB = BASE_I(), iE = EMITTER_I();
        m_icNow = qFabs( iC );
        m_pNow  = qMax( 0.0, vC*iC + vB*iB + vE*iE );   // Power into the part (true currents)
        m_vceNow = vce;
        m_vebNow = -vbe;
        if( vce > m_vceMax ) m_vceMax = vce;
        if( m_icNow > 2*m_icMax && m_icMax > 0 ) m_peakT = t;
    }
    setRegion( t, m_icAvg, m_pAvg );
}

void BJT::setModelStr( QString model )
{
    eBJT::setModel( model );
    update();
}

void BJT::setPnp( bool pnp )
{
    if( pnp != m_PNP ) toCustom("PNP");
    m_PNP = pnp;
    m_changed = true;
    update();
}

void BJT::paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w )
{
    Component::paint( p, o, w );
    
    if( Circuit::self()->animate()
     && fabs(m_baseCurr) > 1e-4 ) p->setBrush( Qt::yellow );
    else                          p->setBrush( Theme::body() );

    p->drawEllipse( m_area );
    p->drawLine(-12, 0,-4,  0 );
    p->drawLine( -4,-8,-4,  8 );
    p->drawLine( -4,-4, 8,-12 );
    p->drawLine( -4, 4, 8, 12 );
    
    p->setBrush( Theme::line() );
    if( m_PNP ){
        QPointF points[3] = {
        QPointF( 0.1, 6.8 ),
        QPointF( 2.4, 10 ),
        QPointF( 4, 7.5 ) };
        p->drawPolygon(points, 3);
    }else{
        QPointF points[3] = {
        QPointF( 6  , 10.7 ),
        QPointF( 2.4, 10 ),
        QPointF( 4  , 7.5 ) };
        p->drawPolygon(points, 3);
    }
    Component::paintSelected( p );
}

// Ratings and the check at their defaults (the model's values, off) are not saved: a circuit
// saved before the Ratings check saves byte-identical
QString BJT::toString()
{
    QString item = "\n<item ";
    for( propGroup pg : m_propGroups )
    {
        if( pg.name == "Board" && !Circuit::self()->getBoard() ) continue;   // As CompBase::toString
        for( ComProperty* prop : pg.propList )
        {
            QString n = prop->name();
            if( ( n == "Ratings" && !m_ratings )
             || ( n == "VCEO"  && !differs( m_vceoR, modelRating( 0 ) ) )
             || ( n == "VEBO"  && !differs( m_veboR, modelRating( 1 ) ) )
             || ( n == "ICmax" && !differs( m_icMax, modelRating( 2 ) ) )
             || ( n == "Ptot"  && !differs( m_ptot,  modelRating( 3 ) ) ) ) continue;
            QString val = prop->toString();
            if( val.isEmpty() ) continue;
            item += n+"=\""+val+"\" ";
        }
    }
    item += "/>\n";
    return item;
}

void BJT::simState( StateIO& s )
{
    eBJT::simState( s );
    s.io( m_region );
    if( m_ratings ){      // Only then: keyframes of circuits without the check are unchanged
        s.io( m_base );
        s.io( m_icNow ); s.io( m_pNow ); s.io( m_icAvg ); s.io( m_pAvg );
        s.io( m_vceMax ); s.io( m_vceNow ); s.io( m_vebNow );
        s.io( m_lastT ); s.io( m_peakT ); s.io( m_peaked );
    }
}
