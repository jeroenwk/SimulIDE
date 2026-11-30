/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QPainter>
#include <QMenu>
#include <QtMath>
#include <algorithm>
#include <cmath>

#include "resistor.h"
#include "itemlibrary.h"
#include "circuitwidget.h"
#include "circuit.h"
#include "statusview.h"
#include "eventlog.h"
#include "simulator.h"
#include "simstate.h"
#include "e-pin.h"
#include "pin.h"

#include "doubleprop.h"
#include "boolprop.h"

#define tr(str) simulideTr("Resistor",str)

Component* Resistor::construct( QString type, QString id )
{ return new Resistor( type, id ); }

LibraryItem* Resistor::libraryItem()
{
    return new LibraryItem(
        tr("Resistor"),
        "Resistors",
        "resistor.png",
        "Resistor",
        Resistor::construct);
}

Resistor::Resistor( QString type, QString id )
        : Comp2Pin( type, id )
        , eResistor( id )
        , m_cp( id+"-Cp" )
{
    m_cp.setPins( [this](){ return std::make_pair( (ePin*)m_pin[0], (ePin*)m_pin[1] ); } );
    m_cp.setMj( 0 );

    m_ePin[0] = m_pin[0];
    m_ePin[1] = m_pin[1];
    setThermalNoise( true );   // Transient noise: a physical resistor

    m_pin[0]->setLength( 5 );
    m_pin[1]->setLength( 5 );

    addPropGroup( { tr("Main"), {
        new DoubProp<Resistor>("Resistance", tr("Resistance"), "Ω"
                              , this, &Resistor::resistance, &Resistor::setResistance ),
        new DoubProp<Resistor>("Cp", tr("Parallel Capacitance (0 = none)"), "pF"
                              , this, &Resistor::cp, &Resistor::setCp ),
        new DoubProp<Resistor>("Power", tr("Power Rating"), "W"
                              , this, &Resistor::power, &Resistor::setPower ),
        new BoolProp<Resistor>("Overheat", tr("Overheat check (heat, states, burns open)"), ""
                              , this, &Resistor::overheat, &Resistor::setOverheat ),
    }, 0 } );

    addPropGroup( { tr("Heat"), {
        new DoubProp<Resistor>("Tau", tr("Thermal Time Constant (0 = from the rating)"), "s"
                              , this, &Resistor::tau, &Resistor::setTau ),
        new DoubProp<Resistor>("BurnAt", tr("Burns at, × rated power (0 = never)"), ""
                              , this, &Resistor::burnAt, &Resistor::setBurnAt ),
        new BoolProp<Resistor>("Burnt", tr("Burnt open"), ""
                              , this, &Resistor::burntProp, &Resistor::setBurntProp, propNoCopy ),
        showStateProp()
    }, 0 } );

    setShowProp("Resistance");
    setPropStr("Resistance", "100");
    setPower( 0.25 );
}
Resistor::~Resistor(){}

// ---- Properties ------------------------------------------------------------------------------

// A change during a run holds the simulation, unless it is already paused (then resumeSim()
// would also undo the user's pause)
static bool holdSim()
{
    Simulator* sim = Simulator::self();
    bool held = sim->simState() > SIM_PAUSED;
    if( held ) sim->pauseSim();
    return held;
}

void Resistor::setResistance( double r )
{
    if( r < 1e-12 ) r = 1e-12;
    m_r = r;
    if( m_burnt && m_heatOn ) return;                  // Stays open: the value is for a repair
    eResistor::setResSafe( r );
}

double Resistor::tauUsed()
{
    if( m_tauSet > 0 ) return m_tauSet;
    return std::max( 1.0, 20*std::sqrt( m_power ) );  // [INFERRED] 0.25 W: 10 s, 3 W: 35 s, 10 W: 63 s
}

void Resistor::setConsts()
{
    m_tau = tauUsed();
    m_invTau = 1/m_tau;
    m_invP = 1/m_power;
    m_h = std::max( (uint64_t)1, (uint64_t)( m_tau/50*1e12 ) );
}

// A heat setting changed during a run: the heat so far with the old one, from now with the new
void Resistor::heatChange( std::function<void()> change )
{
    Simulator* sim = Simulator::self();
    bool live = m_heatOn && !m_burnt && sim && sim->isRunning();
    bool held = live && holdSim();
    if( live ) flush( sim->circTime() );
    change();
    setConsts();
    if( live ){
        if( eventTime ) sim->cancelEvents( this );
        m_predU = 0;
        powerNow( sim->circTime() );
    }
    if( held ) sim->resumeSim();
}

void Resistor::setPower( double p ) { if( p > 0 ) heatChange( [&](){ m_power = p; } ); }
void Resistor::setTau( double t )   { heatChange( [&](){ m_tauSet = t > 0 ? t : 0; } ); }
void Resistor::setBurnAt( double b ){ heatChange( [&](){ m_burnAt = b > 1 ? b : 0; } ); }

void Resistor::powerNow( uint64_t t )                  // Power of the present solution, then plan
{
    if( !m_ePin[0]->isConnected() || !m_ePin[1]->isConnected() ) return;
    double v = m_ePin[0]->getVoltage()-m_ePin[1]->getVoltage();
    m_u = v*v*m_admit*m_invP;
    m_tPrev = t;
    updateState( t );
    if( !m_burnt ) planNext( t );
}

void Resistor::setOverheat( bool on )
{
    if( on == m_heatOn ) return;
    Simulator* sim = Simulator::self();
    bool running = sim && sim->isRunning();
    bool held = running && holdSim();

    m_heatOn = on;
    bool conn = m_ePin[0] && m_ePin[1] && m_ePin[0]->isConnected() && m_ePin[1]->isConnected();
    if( on ){
        if( !m_stateLog ) enableStates( m_showState );     // Only rated parts carry a state
        sim->addToUpdateList( this );
        if( running ){
            setConsts();
            m_th = m_S = m_u = m_predU = 0;
            m_tFlush = m_tPrev = sim->circTime();
            m_level = -1;
            updateState( m_tFlush );
            if( conn ){
                m_ePin[0]->changeCallBack( this ); m_ePin[1]->changeCallBack( this );
                powerNow( m_tFlush );                  // A quiet circuit calls back no more
            }
        }
    }else{
        sim->remFromUpdateList( this );
        if( running ){
            if( conn ){ m_ePin[0]->changeCallBack( this, false ); m_ePin[1]->changeCallBack( this, false ); }
            if( eventTime ) sim->cancelEvents( this );
            if( m_burnt ) eResistor::setRes( m_r );
        }
        m_burnt = false;
        m_level = -1;
        clearStates();
    }
    if( held ) sim->resumeSim();
    m_repaint = true;
    update();
}

void Resistor::setBurntProp( bool b )
{
    if( b == m_burnt ) return;
    if( !b ){ repair(); return; }
    Simulator* sim = Simulator::self();
    if( m_heatOn && sim->isRunning() ){                // Burnt by hand
        bool held = holdSim();
        flush( sim->circTime() );
        burn( sim->circTime(), false );
        if( held ) sim->resumeSim();
    }else{
        m_burnt = true;
        m_burntBySim = false;
    }
    update();
}

void Resistor::repair()                                // A new resistor, cold
{
    Simulator* sim = Simulator::self();
    bool running = sim->isRunning() && m_heatOn;
    bool held = running && holdSim();
    m_burnt = m_burntBySim = false;
    m_burntAt = -1;
    m_th = m_S = m_u = m_predU = 0;
    if( running ){
        if( eventTime ) sim->cancelEvents( this );
        m_tFlush = m_tPrev = sim->circTime();
        eResistor::setRes( m_r );
        m_level = -1;
        updateState( m_tFlush );
    }
    if( held ) sim->resumeSim();
    m_repaint = true;
    update();
}

// ---- Simulation (only with Overheat on) -------------------------------------------------------
// Heat θ in units of the rated rise: τ dθ/dt = P/Prated − θ (steady θ = P/Prated). The power is
// constant between two solves, so the update over an interval is exact, from its mean power.

void Resistor::initialize()
{
    if( !m_heatOn ) return;
    if( m_burnt && m_burntBySim ) m_burnt = false;     // Restart: a new resistor
    setConsts();
    m_th = m_S = m_u = m_predU = 0;
    m_tFlush = m_tPrev = 0;
    if( !m_burnt ) m_burntAt = -1;
    m_msgPending = false;
    m_level = -1;
    clearStates();
    if( m_burnt ){ m_level = 2; reportState("BURNT", stFault ); }
    m_repaint = true;
}

void Resistor::stamp()
{
    if( m_heatOn ){
        m_admit = m_burnt ? 0 : 1/m_r;
        if( m_ePin[0]->isConnected() && m_ePin[1]->isConnected() ){
            m_ePin[0]->changeCallBack( this );
            m_ePin[1]->changeCallBack( this );
        }
    }
    eResistor::stamp();
}

void Resistor::integrate( uint64_t t )
{
    if( t <= m_tPrev ) return;
    m_S += m_u*( t-m_tPrev )*1e-12;
    m_tPrev = t;
}

void Resistor::flush( uint64_t t )
{
    integrate( t );
    if( t > m_tFlush ){
        double dt = ( t-m_tFlush )*1e-12;
        double u  = m_S/dt;
        m_th = u+( m_th-u )*std::exp( -dt/m_tau );
    }
    m_S = 0;
    m_tFlush = t;
}

void Resistor::schedule( uint64_t t, uint64_t at )
{
    Simulator* sim = Simulator::self();
    if( eventTime ) sim->cancelEvents( this );
    sim->addEvent( at > t ? at-t : 1, this );
}

// Seconds until θ reaches `level` at constant u: -1 if it never does
double Resistor::timeToLevel( double u, double level )
{
    if( ( m_th < level && u <= level ) || ( m_th > level && u >= level ) ) return -1;
    if( m_th == level ) return 0;
    return m_tau*std::log( ( m_th-u )/( level-u ) );
}

// Once per converged solution that moved a pin. A few flops; the exact update (one exp) every
// τ/50 or when it could be near burning; one event at most when nothing else changes
void Resistor::voltChanged()
{
    if( !m_heatOn || m_burnt ) return;
    uint64_t t = Simulator::self()->circTime();
    integrate( t );
    double v = m_ePin[0]->getVoltage()-m_ePin[1]->getVoltage();
    m_u = v*v*m_admit*m_invP;

    double bound = m_th+m_S*m_invTau;                  // Upper bound of θ now (dθ/dt <= u/τ)
    bool nearBurn = m_burnAt > 0 && bound >= 0.95*m_burnAt;
    if( nearBurn || t-m_tFlush >= m_h ){
        flush( t );
        updateState( t );
        if( !m_burnt ) planNext( t );
        return;
    }
    if( m_burnAt > 0 && m_u > m_burnAt && ( m_predU == 0 || m_u > m_predU ) )
    {                                                  // Overload: no later than the earliest burn
        double s = ( m_burnAt-bound )*m_tau/m_u;
        uint64_t at = t+std::max( (uint64_t)1, (uint64_t)( s*1e12 ) );
        if( !eventTime || at < eventTime ) schedule( t, at );
        m_predU = m_u;
    }
    if( !eventTime || eventTime > t+m_h ) schedule( t, t+m_h );   // A quiet circuit: one more update
}

// The next exact state change at the present power (HOT, back to OK, burning): earlier only
void Resistor::planNext( uint64_t t )
{
    double best = -1;
    auto consider = [&]( double s ){ if( s >= 0 && ( best < 0 || s < best ) ) best = s; };
    if( m_level <= 0 ) consider( timeToLevel( m_u, 1 ) );
    else               consider( timeToLevel( m_u, 0.9 ) );
    if( m_burnAt > 0 ){ consider( timeToLevel( m_u, m_burnAt ) ); m_predU = m_u; }
    if( best < 0 ) return;
    uint64_t at = t+std::max( (uint64_t)1, (uint64_t)std::ceil( best*1e12 ) );
    if( !eventTime || at < eventTime ) schedule( t, at );
}

void Resistor::runEvent()
{
    m_predU = 0;
    if( !m_heatOn || m_burnt ) return;
    uint64_t t = Simulator::self()->circTime();
    flush( t );
    updateState( t );
    if( !m_burnt ) planNext( t );
}

// OK (green) -> HOT (amber) at θ = 1 (dissipating above its rating, on average over τ), back
// below 0.9; BURNT (red) at θ = BurnAt: it opens
void Resistor::updateState( uint64_t t )
{
    if( m_burnAt > 0 && m_th >= m_burnAt*( 1-1e-9 ) ){ burn( t, true ); return; }
    int lvl = m_level < 0 ? 0 : m_level;
    if( lvl == 0 ){ if( m_th >= 1-1e-9 ) lvl = 1; }
    else if( m_th < 0.9 ) lvl = 0;
    if( lvl == m_level ) return;
    m_level = lvl;
    reportState( lvl ? "HOT" : "OK", lvl ? stWait : stOn );
    m_repaint = true;
}

void Resistor::burn( uint64_t t, bool bySim )
{
    m_burnt = true;
    m_burntBySim = bySim;
    m_burntAt = t*1e-12;
    m_burnP = m_u*m_power;
    if( eventTime ) Simulator::self()->cancelEvents( this );
    m_predU = m_u = 0;
    eResistor::setAdmit( 0 );
    m_level = 2;
    reportState("BURNT", stFault );
    m_msgPending = bySim;
    m_repaint = true;
}

double Resistor::heatNow()
{
    Simulator* sim = Simulator::self();
    if( m_burnt || !sim->isRunning() ) return m_th;
    uint64_t t = sim->circTime();
    if( t <= m_tFlush ) return m_th;
    double S  = m_S+( t > m_tPrev ? m_u*( t-m_tPrev )*1e-12 : 0 );
    double dt = ( t-m_tFlush )*1e-12;
    double u  = S/dt;
    return u+( m_th-u )*std::exp( -dt/m_tau );
}

void Resistor::updateStep()                            // On the update list only with Overheat on
{
    if( m_msgPending ){
        m_msgPending = false;
        uint64_t ps = (uint64_t)( m_burntAt*1e12+0.5 );
        QString text = idLabel()+": "+tr("burnt open")+QString(", dissipating %1 W (rated %2 W)")
                       .arg( m_burnP, 0, 'g', 3 ).arg( m_power, 0, 'g', 3 );
        CircuitWidget::self()->eventMessage("[ "+EventLog::timeStr( ps )+"] "+text
                                            , stFault, getUid(), (int64_t)ps );
    }
    if( m_repaint || m_level == 1 ){ m_repaint = false; update(); }
}

// An unrated resistor saves as before the heat model: properties at their defaults are not written
QString Resistor::toString()
{
    QString item = "\n<item ";
    for( propGroup pg : m_propGroups )
    {
        if( pg.name == "Board" && !Circuit::self()->getBoard() ) continue;   // As CompBase::toString
        for( ComProperty* prop : pg.propList )
        {
            QString n = prop->name();
            if( ( n == "Power"    && m_power == 0.25 )
             || ( n == "Overheat" && !m_heatOn )
             || ( n == "Tau"      && m_tauSet == 0 )
             || ( n == "BurnAt"   && m_burnAt == 4 )
             || ( n == "Burnt"    && !m_burnt )
             || ( n == "Show_State" && m_showState ) ) continue;
            QString val = prop->toString();
            if( val.isEmpty() ) continue;
            item += n+"=\""+val+"\" ";
        }
    }
    item += "/>\n";
    return item;
}

void Resistor::contextMenu( QGraphicsSceneContextMenuEvent* event, QMenu* menu )
{
    if( m_heatOn ){
        QAction* a = menu->addAction( m_burnt ? tr("Replace resistor") : tr("Burn resistor") );
        bool b = !m_burnt;
        QObject::connect( a, &QAction::triggered, [=](){ setPropStr("Burnt", b ? "true" : "false"); } );
        menu->addSeparator();
    }
    Component::contextMenu( event, menu );
}

void Resistor::paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w )
{
    Component::paint( p, o, w );
    if( m_heatOn && m_burnt ){                         // Burnt: red, cracked
        QPen pen = p->pen();
        pen.setColor( StatusView::levelColor( stFault ) );
        p->setPen( pen );
        p->drawRect( m_area );
        p->drawLine( QPointF(-1,-4.5 ), QPointF( 1.5,-1 ) );
        p->drawLine( QPointF( 1.5,-1 ), QPointF(-1.5, 1 ) );
        p->drawLine( QPointF(-1.5, 1 ), QPointF( 1, 4.5 ) );
    }
    else if( m_heatOn && m_level == 1 && StatusView::self() && StatusView::self()->enabled() ){
        QPen pen = p->pen();                           // HOT: amber, thicker as it heats
        double over = std::min( 1.0, std::max( 0.0, ( heatNow()-1 )/std::max( 1.0, m_burnAt-1 ) ) );
        pen.setColor( StatusView::levelColor( stWait ) );
        pen.setWidthF( pen.widthF()+1.5*over );
        p->setPen( pen );
        p->drawRect( m_area );
    }
    else p->drawRect( m_area );

    Component::paintSelected( p );
}

void Resistor::simState( StateIO& s )
{
    eResistor::simState( s );
    if( !m_heatOn ) return;           // Unrated use: the same keyframe as before the heat model
    s.io( m_tau );
    s.io( m_h );
    s.io( m_th );
    s.io( m_tFlush );
    s.io( m_tPrev );
    s.io( m_u );
    s.io( m_S );
    s.io( m_predU );
    s.io( m_level );
    s.io( m_burnt );
    s.io( m_burntBySim );
    s.io( m_burntAt );
    s.io( m_burnP );
}
