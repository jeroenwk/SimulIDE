/***************************************************************************
 *   SimulIDE command line control interface                              *
 *   Measurement and interaction commands                                  *
 ***( see copyright.txt file at root folder )*******************************/

#include <QDebug>
#include <limits>
#include <algorithm>

#include "ledbase.h"
#include "capacitorbase.h"
#include "inductor.h"
#include "transformer.h"
#include "chargeview.h"
#include "statusview.h"
#include "statelog.h"
#include "eventlog.h"
#include "mcu.h"
#include "scriptcpu.h"
#include <QGraphicsProxyWidget>
#include <QAbstractButton>
#include <QAbstractSlider>
#include <cmath>

#include "cliapi.h"
#include "inspector.h"
#include "connector.h"
#include <QRegExp>
#include "subcircuit.h"
#include "clirefs.h"
#include "circuit.h"
#include "component.h"
#include "pin.h"
#include "simulator.h"
#include "meter.h"
#include "probe.h"
#include "freqmeter.h"
#include "e-led.h"
#include "e-resistor.h"
#include "varistor.h"
#include "diode.h"
#include "lamp.h"
#include "fuse.h"
#include "resistor.h"
#include "bjt.h"
#include "triac.h"
#include "unijunction.h"
#include "mosfet.h"
#include "jfet.h"
#include "currreg.h"
#include "photosensor.h"
#include "optocoupler.h"
#include "crystal.h"
#include "pllvco.h"
#include "noisesource.h"
#include "lm2575.h"
#include "mf5.h"
#include "powermeter.h"
#include "plotbase.h"
#include "datachannel.h"
#include "oscope.h"
#include "logicanalizer.h"

namespace
{
void requireSim()
{
    if( !Simulator::self()->isRunning() )
        throw CliError("simulation is not running: use sim start or sim run --for <time> first");
}

QJsonValue num( double v ) { return std::isfinite( v ) ? QJsonValue( v ) : QJsonValue(); }

QList<QPair<QString, ScriptCpu*>> statusCores( Component* comp ) { return StatusView::statusCores( comp ); }

QJsonObject statusJson( QString block, const ScriptCpu::StatusEvent& e, bool withTime )
{
    QJsonObject o;
    if( !block.isEmpty() ) o["block"] = block;
    o["text"]  = e.text;
    o["level"] = Component::statusLevelStr( e.level );
    if( withTime ) o["time"] = Cli::timeStr( e.time );
    return o;
}

QJsonObject readComp( Component* comp )
{
    QJsonObject o{ {"uid", comp->getUid() }, {"type", comp->itemType() } };

    if( PowerMeter* pm = dynamic_cast<PowerMeter*>( comp ) )   // docs/POWER_METER.md
    {
        o["value"]  = num( pm->value() );      // The power: now, or the block's mean (Reading)
        o["unit"]   = pm->unit();
        o["reading"] = pm->reading();
        o["over"]   = Cli::timeStr( (uint64_t)( pm->avgTime()*1e12 + 0.5 ) );   // V, I and the power factor: always over this
        o["v_rms"]  = num( pm->voltRms() );
        o["i_rms"]  = num( pm->currRms() );
        o["apparent"] = num( pm->apparentPower() );
        o["power_factor"] = num( pm->powerFactor() );
        o["display"] = QJsonArray::fromStringList( pm->faceLines() );   // The face's lines, as shown
    }
    else if( Meter* m = dynamic_cast<Meter*>( comp ) )
    {
        o["value"] = num( m->value() );
        o["unit"]  = m->unit();
        o["reading"] = m->reading();          // Instant, or Mean / RMS over Avg_Time
        if( m->reading() != "Instant" ) o["over"] = Cli::timeStr( (uint64_t)( m->avgTime()*1e12 + 0.5 ) );
    }
    else if( Probe* p = dynamic_cast<Probe*>( comp ) )
    {
        o["value"] = num( p->voltage() );
        o["unit"]  = "V";
        o["high"]  = p->voltage() >= p->threshold();
    }
    else if( FreqMeter* f = dynamic_cast<FreqMeter*>( comp ) )
    {
        o["value"] = num( f->frequency() );
        o["unit"]  = "Hz";
    }
    else if( eLed* led = dynamic_cast<eLed*>( comp ) )
    {
        o["brightness"] = num( led->brightness() );
        o["current"]    = num( led->overCurrent()*led->maxCurrent() );
        o["overloaded"] = led->overCurrent() > 1.5;
        if( LedBase* lb = dynamic_cast<LedBase*>( comp ) )   // Ratings (docs/PART_STATES.md)
        {
            o["overloaded"]   = lb->maxCurrent() > 0 && lb->avgCurrent() > lb->maxCurrent();
            o["current_avg"]  = num( lb->avgCurrent() );    // I low-passed (100 ms), vs Max Current (IF)
            o["current_peak"] = num( lb->peakCurrent() );   // Largest I since the start, vs Peak Current (IFP)
        }
    }
    else if( CapacitorBase* cap = dynamic_cast<CapacitorBase*>( comp ) )
    {
        ChargeView* cv = ChargeView::self();
        o["voltage"]     = num( cap->capVolt() );
        o["level"]       = num( cap->chargeLevel() );
        o["vref"]        = num( cap->chargeRef() );
        o["vref_source"] = ChargeView::refSourceStr( cap->ownChargeRef() ? (int)ChargeView::refCapacitor
                                                                         : cv->refSource() );
        if( cap->maxVolt() > 0 ) o["rating"] = num( cap->maxVolt() );
        QStringList flags = cap->chargeFlags();
        if( !flags.isEmpty() ) o["flag"] = flags.join(",");
    }
    else if( Inductor* ind = dynamic_cast<Inductor*>( comp ) )
    {
        ChargeView* cv = ChargeView::self();
        o["current"]     = num( ind->indCurr() );
        o["level"]       = num( ind->currentLevel() );
        o["iref"]        = num( ind->currentRef() );
        o["iref_source"] = ChargeView::refSourceStr( ind->ownCurrentRef() ? (int)ChargeView::refPart
                                                                          : cv->irefSource() );
        if( ind->maxCurrent() > 0 ) o["rating"] = num( ind->maxCurrent() );
        if( ind->isat() > 0 ){                     // specs/saturation-and-fet-ratings.md § 2
            o["isat"]  = num( ind->isat() );
            o["l_now"] = num( ind->lNow() );       // Incremental inductance at the present current
        }
        QStringList flags = ind->currentFlags();
        if( !flags.isEmpty() ) o["flag"] = flags.join(",");
    }
    else if( Transformer* tr = dynamic_cast<Transformer*>( comp ) )
    {
        ChargeView* cv = ChargeView::self();
        for( CoilGauge* cg : tr->coilGauges() )
        {
            o["i_"+cg->name]     = num( cg->coil->current() );
            o["level_"+cg->name] = num( cg->gaugeLevel() );
        }
        o["iref"]        = num( tr->currentRef() );
        o["iref_source"] = ChargeView::refSourceStr( tr->ownCurrentRef() ? (int)ChargeView::refPart
                                                                         : cv->irefSource() );
    }
    else if( comp->itemType() == "Resistor" )
    {
        eResistor* r = dynamic_cast<eResistor*>( comp );
        std::vector<Pin*> pins = comp->getPins();
        if( r && pins.size() == 2 && pins[0]->isConnected() && pins[1]->isConnected() && r->res() > 0 )
        {
            double v = pins[0]->getVoltage() - pins[1]->getVoltage();
            o["voltage"] = num( v );
            o["current"] = num( v/r->res() );
            o["power"]   = num( v*v/r->res() );
        }
        if( Resistor* rs = dynamic_cast<Resistor*>( comp ) )   // specs/resistor-heat.md
        {
            o["power_rating"] = num( rs->power() );
            if( rs->overheat() ){
                o["heat"]     = num( rs->heatNow() );      // × the rated rise (1 = at its rating)
                o["burnt"]    = rs->burntProp();
                o["burnt_at"] = rs->burntAt() >= 0 ? QJsonValue( num( rs->burntAt() ) ) : QJsonValue();
                static const char* names[] = { "OK", "HOT", "BURNT" };
                int l = rs->heatLevel();
                o["state"] = l >= 0 && l <= 2 ? names[l] : "";
    }   }   }
    else if( Lamp* lamp = dynamic_cast<Lamp*>( comp ) )
    {
        std::vector<Pin*> pins = comp->getPins();
        if( pins[0]->isConnected() && pins[1]->isConnected() )
        {
            double v = pins[0]->getVoltage() - pins[1]->getVoltage();
            double r = lamp->filamentRes();
            o["voltage"]    = num( v );
            o["current"]    = num( v/r );
            o["power"]      = num( v*v/r );
            o["resistance"] = num( r );
            if( lamp->thermal() ){
                o["temperature"] = num( lamp->temperature() );
                o["radiated"]    = num( lamp->radiated() );
    }   }   }
    else if( Fuse* fu = dynamic_cast<Fuse*>( comp ) )     // specs/fuse.md § 5.1
    {
        std::vector<Pin*> pins = comp->getPins();
        if( pins[0]->isConnected() && pins[1]->isConnected() )
        {
            double v = pins[0]->getVoltage() - pins[1]->getVoltage();
            double i = fu->blown() && !fu->resistorMode() ? 0 : v/fu->resistance();
            o["voltage"] = num( v );
            o["current"] = num( i );
            o["power"]   = num( v*i );
        }
        o["model"] = fu->resistorMode() ? "Resistor" : "Fuse";
        o["resistance"] = num( fu->resistance() );
        if( !fu->resistorMode() ){
            o["heat"]     = num( 100*fu->heatNow() );       // % of melting
            o["i2t"]      = num( fu->i2tSum() );            // A²s since the start
            o["i2t_melt"] = num( fu->i2tUsed() );
            o["blown"]    = fu->blown();
            o["blown_at"] = fu->blownAt() >= 0 ? QJsonValue( num( fu->blownAt() ) ) : QJsonValue();
    }   }
    else if( Varistor* va = dynamic_cast<Varistor*>( comp ) )
    {
        std::vector<Pin*> pins = comp->getPins();
        if( pins[0]->isConnected() && pins[1]->isConnected() )
        {
            double v = pins[0]->getVoltage() - pins[1]->getVoltage();
            double i = va->current();
            o["voltage"] = num( v );
            o["current"] = num( i );
            o["power"]   = num( v*i );
        }
        o["alpha"] = num( va->alpha() );            // Power-law exponent from the datasheet points
    }
    else if( Diode* d = dynamic_cast<Diode*>( comp ) )   // Voltage across and current, anode to cathode (create-circuit #224)
    {
        std::vector<Pin*> pins = comp->getPins();
        if( pins.size() >= 2 && pins[0]->isConnected() && pins[1]->isConnected() )
        {
            double v = pins[0]->getVoltage() - pins[1]->getVoltage();
            double i = d->diodeCurrent();
            o["voltage"] = num( v );
            o["current"] = num( i );
            o["power"]   = num( v*i );
            o["current_avg"]  = num( d->avgCurrent() );    // |I| low-passed (100 ms), vs Max Current
            o["current_peak"] = num( d->peakCurrent() );   // Largest |I| since the start, vs Surge Current
    }   }
    else if( BJT* q = dynamic_cast<BJT*>( comp ) )   // Terminal currents (into the part) and the region
    {
        const char* names[3] = { "collector", "emitter", "base" };
        std::vector<Pin*> pins = comp->getPins();
        for( int i=0; i<3; ++i )
            if( pins[i]->isConnected() && pins[i]->hasTrueCurrent() ) o[ QString("i_")+names[i] ] = num( pins[i]->trueCurrent() );
        if( q->ratings() ){                        // specs/part-ratings.md § 3
            o["ratings"] = true;
            o["ic_avg"]  = num( q->icAvg() );      // |IC| low-passed (100 ms), vs ICmax
            o["p_avg"]   = num( q->pAvg() );       // Power low-passed (100 ms), vs Ptot
            o["vce_max"] = num( q->vceMax() );     // Highest VCE since the start, vs VCEO
        }
    }
    else if( Unijunction* u = dynamic_cast<Unijunction*>( comp ) )   // specs/saturation-and-fet-ratings.md § 7
    {
        o["i_main"] = num( u->mainCurrent() );        // Into the emitter (UJT) / anode (PUT)
        if( u->ratings() ){
            o["ratings"] = true;
            o["i_avg"] = num( u->iAvg() );
            o["p_avg"] = num( u->pAvg() );
        }
    }
    else if( Triac* tr = dynamic_cast<Triac*>( comp ) )   // specs/part-ratings.md § 5
    {
        o["gate"]   = tr->gateStr();
        o["i_main"] = num( tr->mainCurrent() );   // MT2 -> MT1
        o["i_gate"] = num( tr->gateCurrent() );   // Into the gate pin
        if( tr->ratings() ){ o["ratings"] = true; o["it_rms"] = num( tr->itRmsNow() ); }
    }
    else if( Mosfet* m = dynamic_cast<Mosfet*>( comp ) )   // Drain current and the region
    {
        std::vector<Pin*> pins = comp->getPins();   // drain, source, gate
        if( pins[0]->isConnected() && pins[1]->isConnected() ){
            o["vgs"] = num( pins[2]->isConnected() ? pins[2]->getVoltage()-pins[1]->getVoltage() : 0 );
            o["vds"] = num( pins[0]->getVoltage()-pins[1]->getVoltage() );
            if( pins[0]->hasTrueCurrent() ) o["i_drain"] = num( pins[0]->trueCurrent() );   // The channel's
            else                            o["i_drain"] = num( pins[0]->getCurrent() );
        }
        if( m->ratings() ){                        // specs/saturation-and-fet-ratings.md § 4
            o["ratings"] = true;
            o["i_body"]  = num( m->bodyCurrent() ); // Body diode, source -> drain (N channel)
            o["id_avg"]  = num( m->idAvg() );       // |ID| low-passed (100 ms), vs ID
            o["p_avg"]   = num( m->pAvg() );        // Power low-passed (100 ms), vs Ptot
            o["vds_max"] = num( m->vdsMax() );      // Highest VDS since the start, vs VDS
        }
    }
    else if( Jfet* j = dynamic_cast<Jfet*>( comp ) )   // Drain and gate current and the region
    {
        if( j->ratings() ){                        // specs/saturation-and-fet-ratings.md § 5
            o["ratings"] = true;
            o["ig_avg"]  = num( j->igAvg() );       // Forward gate current low-passed (100 ms), vs IG
            o["p_avg"]   = num( j->pAvg() );
            o["vds_max"] = num( j->vdsMax() );
        }
        std::vector<Pin*> pins = comp->getPins();   // drain, source, gate
        if( pins[0]->isConnected() && pins[1]->isConnected() ){
            o["vgs"] = num( pins[2]->isConnected() ? pins[2]->getVoltage()-pins[1]->getVoltage() : 0 );
            o["vds"] = num( pins[0]->getVoltage()-pins[1]->getVoltage() );
            if( pins[0]->hasTrueCurrent() ) o["i_drain"] = num( pins[0]->trueCurrent() );
            if( pins[2]->hasTrueCurrent() ) o["i_gate"]  = num( pins[2]->trueCurrent() );
        }
    }
    else if( PhotoSensor* ps = dynamic_cast<PhotoSensor*>( comp ) )   // Light, photocurrent and the main current
    {
        o["lux"]     = num( ps->lux() );   // the light pin's with Light_Pin on, not the hidden dial (#772)
        o["i_photo"] = num( ps->photoCurrent() );
        if( Photodiode* pd = dynamic_cast<Photodiode*>( comp ) ) o["current"] = num( pd->diodeCurrent() );
        else if( Phototransistor* pt = dynamic_cast<Phototransistor*>( comp ) ){
            o["i_collector"] = num( pt->collectorCurrent() );
            if( pt->ratings() ){                   // specs/saturation-and-fet-ratings.md § 6
                o["ratings"] = true;
                o["ic_avg"]  = num( pt->icAvg() );
                o["p_avg"]   = num( pt->pAvg() );
                o["vce_max"] = num( pt->vceMax() );
            }
        }
    }
    else if( OptoBase* op = dynamic_cast<OptoBase*>( comp ) )   // LED current and the output side
    {
        o["i_led"] = num( op->ledCurrent() );
        if( OptoTransistor* ot = dynamic_cast<OptoTransistor*>( comp ) ){
            std::vector<Pin*> pins = comp->getPins();
            o["i_photo"] = num( ot->photoCurrent() );
            if( pins[2]->isConnected() && pins[2]->hasTrueCurrent() ) o["i_collector"] = num( pins[2]->trueCurrent()+ot->photoCurrent() );
        }
        else if( OptoTriac* tr = dynamic_cast<OptoTriac*>( comp ) ){ o["on"] = tr->isOn(); o["i_main"] = num( tr->mainCurrent() ); }
        else if( OptoLogic* ol = dynamic_cast<OptoLogic*>( comp ) ) o["out_low"] = ol->outLow();
    }
    else if( Crystal* xt = dynamic_cast<Crystal*>( comp ) )   // Motional current and the derived values
    {
        o["i_motional"] = num( xt->motionalCurrent() );
        o["l1"] = num( xt->l1() );
        o["q"]  = num( xt->q() );
        o["fs"] = num( xt->freq() );
        o["fp"] = num( xt->fp() );
        o["step"] = num( xt->step() );
    }
    else if( Cd4046* pl = dynamic_cast<Cd4046*>( comp ) )   // VCO timing current, phase comparator II state
    {
        o["i_vco"] = num( pl->vcoCurrent() );
        o["pc2"] = pl->pc2Up() ? "up" : pl->pc2Down() ? "down" : "off";
    }
    else if( Ne566* vc = dynamic_cast<Ne566*>( comp ) )
    {
        o["i_timing"] = num( vc->timingCurrent() );
        o["charging"] = vc->charging();
    }
    else if( NoiseSource* ns = dynamic_cast<NoiseSource*>( comp ) ) o["voltage"] = num( ns->voltage() );
    else if( Lm2575* sr = dynamic_cast<Lm2575*>( comp ) )   // Duty cycle, switch, current-limited cycles
    {
        o["duty"] = num( sr->duty() );
        o["switch_on"] = sr->switchOn();
        o["i_switch"] = num( sr->switchCurrent() );
        o["limited"] = sr->limited();
    }
    else if( Mf5* mf = dynamic_cast<Mf5*>( comp ) )   // Clock ratio and the integrator states (V from AGND)
    {
        o["ratio"] = mf->ratio();
        o["bp"] = num( mf->bp() );
        o["lp"] = num( mf->lp() );
    }
    else if( CurrReg* cr = dynamic_cast<CurrReg*>( comp ) )   // Current Source IC: headroom, set and bias currents
    {
        std::vector<Pin*> pins = comp->getPins();   // V+, V-, R
        if( pins[0]->isConnected() && pins[1]->isConnected() ){
            o["voltage"] = num( cr->headroom() );
            o["v_r"]     = num( cr->vR() );
            o["i_set"]   = num( cr->iSet() );
            o["i_r"]     = num( cr->iR() );
            o["i_bias"]  = num( cr->iBias() );
            o["power"]   = num( cr->headroom()*cr->iSet() );
        }
    }
    else if( comp->itemType() == "MCU" )          // Scripted core placed on its own: its state text
    {
        QString state = comp->getValLabelText();
        if( !state.isEmpty() ) o["state"] = state;
    }
    else if( SubCircuit* sub = dynamic_cast<SubCircuit*>( comp ) )
    {
        // Scripted cores inside (datasheet parts): the state text they show (component.showValue)
        // One core: its text; several (one per datasheet block): "LABEL: text | LABEL: text"
        QStringList states;
        int cores = 0;
        for( Component* inner : *sub->compList() )
        {
            if( inner->itemType() != "MCU" ) continue;
            cores++;
            QString state = inner->getValLabelText();
            // Inside a subcircuit the label is the uid ("MT7833A_supply-1"): keep "supply"
            QString name = inner->getUid().section('-', 0, -2 );
            if( name.contains('_') ) name = name.section('_', -1 );
            if( !state.isEmpty() ) states.append( name+": "+state );
        }
        if( cores == 1 && states.size() == 1 ) o["state"] = states.first().section(": ", 1 );
        else if( !states.isEmpty() )           o["state"] = states.join(" | ");
    }

    if( StateLog* log = comp->stateLog() )        // A built-in part's operating state (BJT, MOSFET...)
    {
        StateLog::Event e = log->current();
        if( e.level >= 0 ) o["state"] = e.text;
    }
    QJsonArray status;                            // States reported with setStatus (StatusView)
    for( auto& core : statusCores( comp ) )
        if( core.second->status().level >= 0 ) status.append( statusJson( core.first, core.second->status(), false ) );
    if( !status.isEmpty() ) o["status"] = status;

    QJsonObject volts;
    std::vector<Pin*> pins = comp->getPins();
    for( Pin* pin : pins ) if( pin && pin->isConnected() )
    {
        QString ref = CliRefs::pinRef( pin );
        volts[ref.mid( ref.lastIndexOf('.')+1 )] = num( pin->getVoltage() );
    }
    if( !volts.isEmpty() ) o["pins"] = volts;
    return o;
}

//--- Interactive widgets embedded in components ---------------------------

struct Control { QWidget* widget; QAbstractButton* button; QAbstractSlider* slider; };

void collectControls( QGraphicsItem* item, QList<Control>& out )
{
    for( QGraphicsItem* child : item->childItems() )
    {
        if( QGraphicsProxyWidget* proxy = dynamic_cast<QGraphicsProxyWidget*>( child ) )
        {
            QWidget* w = proxy->widget();
            if( !w ) continue;
            QList<QWidget*> widgets{ w };
            widgets += w->findChildren<QWidget*>();
            for( QWidget* x : widgets )
            {
                if( QAbstractButton* b = qobject_cast<QAbstractButton*>( x ) ) out.append( { x, b, nullptr } );
                else if( QAbstractSlider* s = qobject_cast<QAbstractSlider*>( x ) ) out.append( { x, nullptr, s } );
        }   }
        collectControls( child, out );   // Child components (e.g. keypad buttons)
}   }

QList<Control> controls( Component* comp )
{
    QList<Control> list;
    collectControls( comp, list );
    return list;
}

QJsonObject controlJson( const Control& c, int i )
{
    QJsonObject o{ {"index", i } };
    if( c.button ){
        o["kind"] = c.button->isCheckable() ? "toggle" : "button";
        if( !c.button->text().isEmpty() ) o["text"] = c.button->text();
        if( c.button->isCheckable() ) o["checked"] = c.button->isChecked();
        o["down"] = c.button->isDown();
    }else{
        o["kind"]  = "dial";
        o["value"] = c.slider->value();
        o["min"]   = c.slider->minimum();
        o["max"]   = c.slider->maximum();
    }
    return o;
}

Control control( Component* comp, QString idx, bool wantButton )
{
    QList<Control> list = controls( comp );
    QList<Control> ofKind;
    for( Control& c : list ) if( wantButton ? c.button != nullptr : c.slider != nullptr ) ofKind.append( c );
    if( ofKind.isEmpty() )
        throw CliError( comp->getUid()+" has no "+( wantButton ? "button/switch" : "dial/slider" )+" control (see: ui controls "+comp->getUid()+")" );

    int i = 0;
    if( !idx.isEmpty() ){
        bool ok;
        i = idx.toInt( &ok );
        if( !ok || i < 0 || i >= ofKind.size() )
            throw CliError( QString("control index must be 0..%1").arg( ofKind.size()-1 ) );
    }
    return ofKind.at( i );
}

QJsonObject compControls( Component* comp )
{
    QJsonArray arr;
    QList<Control> list = controls( comp );
    for( int i=0; i<list.size(); ++i ) arr.append( controlJson( list.at( i ), i ) );
    return QJsonObject{ {"uid", comp->getUid() }, {"controls", arr } };
}
}

// ui click's component form (cli_kbd.cpp owns the "ui click" name and calls this
// for a component instead of an x,y position): click a part's button or toggle its switch
QJsonValue uiClickControl( CliCtx& c )
{
    Component* comp = CliRefs::comp( c.arg( 0, "component") );
    control( comp, c.argOr( 1, ""), true ).button->click();
    return compControls( comp );
}

namespace
{
QJsonObject scopeSettings( PlotBase* plot )
{
    QJsonObject o{
        {"uid",      dynamic_cast<Component*>( plot )->getUid() },
        {"timeDiv",  Cli::timeStr( plot->timeDiv() ) },
        {"trigger",  plot->trigger() > 3 ? QJsonValue("none") : QJsonValue( plot->trigger() ) } };

    if( Oscope* osc = dynamic_cast<Oscope*>( plot ) )
    {
        QStringList timePos = osc->timPos().split(',');
        QJsonArray chans;
        for( int i=0; i<4; ++i )
            chans.append( QJsonObject{
                {"ch",      i },
                {"voltDiv", osc->voltDiv( i ) },
                {"voltPos", osc->voltPos( i ) },
                {"timePos", Cli::timeStr( (uint64_t)qAbs( timePos.value( i ).toLongLong() ) ).prepend( timePos.value( i ).startsWith('-') ? "-":"" ) } } );
        o["channels"] = chans;
        o["autoScale"] = osc->autoSC() > 3 ? QJsonValue("none") : QJsonValue( osc->autoSC() );
        // The scope keeps one sample per slot of time/div / 5000 (the last change in it), in a
        // ring of BufferSize slots: the resolution and the history follow the timebase
        uint64_t slot = osc->timeDiv()*10/50000;
        o["sampleSlot"] = Cli::timeStr( slot );
        o["historyMin"] = Cli::timeStr( slot*(uint64_t)osc->bufferSize() );
        o["trigLevel"] = osc->trigAuto() ? QJsonValue("auto") : QJsonValue( osc->trigLevel() );
    }
    else if( LAnalizer* la = dynamic_cast<LAnalizer*>( plot ) )
    {
        o["voltDiv"] = la->volDiv().toDouble();
        o["timePos"] = Cli::timeStr( (uint64_t)qAbs( la->timePos() ) ).prepend( la->timePos() < 0 ? "-":"" );
    }
    return o;
}

// "none" or a channel number 0..3
int parseChannel( QString v, QString what )
{
    if( v.toLower() == "none" || v.toLower() == "off" ) return 4;
    bool ok;
    int ch = v.toInt( &ok );
    if( !ok || ch < 0 || ch > 3 ) throw CliError( what+" must be a channel 0..3 (Pin0..Pin3) or none");
    return ch;
}

int64_t parseSignedTime( QString v )
{
    v = v.trimmed();
    bool neg = v.startsWith('-');
    int64_t t = (int64_t)Cli::parseTime( neg ? v.mid( 1 ) : v );
    return neg ? -t : t;
}

// Per channel values: "5" (the --ch channel, or all) or "5,5,1,1"
QList<QPair<int,QString>> perChannel( CliCtx& c, QString key )
{
    QList<QPair<int,QString>> out;
    QStringList vals = c.opt( key ).split(',', QString::SkipEmptyParts );
    if( vals.size() > 1 ){
        for( int i=0; i<vals.size() && i<4; ++i ) out.append({ i, vals[i] });
    }else if( c.has("ch") ) out.append({ parseChannel( c.opt("ch"), "--ch"), vals.value( 0 ) });
    else for( int i=0; i<4; ++i ) out.append({ i, vals.value( 0 ) });
    return out;
}
}

void CliApi::registerMeasure()
{
    //--- Measure -------------------------------------------------------------

    add("probe", "probe <pin> [pin ...]", "Voltage at pins (simulation must be running or paused).",
        []( CliCtx& c ) -> QJsonValue
    {
        if( c.pos.isEmpty() ) throw CliError("missing pin (e.g. R1.lPin)");
        requireSim();
        QJsonArray list;
        for( QString ref : c.pos )
        {
            Pin* pin = CliRefs::pin( ref );
            QJsonObject o{ {"ref", CliRefs::pinRef( pin ) } };
            if( pin->isConnected() )
            {
                o["voltage"] = num( pin->getVoltage() );
                o["current"] = num( pin->getCurrent() );   // Into the component (A)
            }
            else                     o["voltage"] = QJsonValue();   // Not connected to any node
            if( Cli::noiseSoFar() ) o["noise"] = Cli::noiseJson();  // The value depends on the noise drawn
            list.append( o );
        }
        return list;
    });

    add("inspect", "inspect <comp|wire> [--ref gnd|<rail>] [--show [--scope]] | inspect --hide | inspect --ref gnd|<rail>", "The live-inspection popup's text for a part or a wire (⌥ over it in the GUI; specs/live-inspect.md). A wire shows its voltage relative to the reference (ground or a rail, ⌥Tab in the GUI) and its current, positive → or ↓ along its first segment. --ref: set the reference of wires. --show: show the popup without ⌥ until --hide (or the simulation stops); --scope: with the mini scope, as ⌥⇧.",
        []( CliCtx& c ) -> QJsonValue
    {
        Inspector* in = Inspector::self();
        if( c.has("hide") ){ in->showOn( nullptr ); in->showOnWire( nullptr ); return QJsonObject{ {"shown", false} }; }
        if( c.has("ref") ){
            QString r = c.opt("ref");
            if( r.isEmpty() || r.toLower() == "gnd" || r.toLower() == "ground" ) in->setRefRail( nullptr );
            else {
                Component* rail = CliRefs::comp( r );
                if( rail->itemType() != "Rail" ) throw CliError( rail->getUid()+" is not a rail" );
                in->setRefRail( rail );
            }
            if( c.pos.isEmpty() ) return QJsonObject{ {"ref", Inspector::refName( in->refRail() )} };
        }
        if( c.pos.isEmpty() ) throw CliError("missing component or wire");
        requireSim();
        Connector* con = nullptr;
        for( Connector* w : *Circuit::self()->conList() ) if( w->getUid() == c.pos[0] ) con = w;
        auto plain = []( QString html ){
            QString text = html;
            text.replace("</b>", "\n").replace("</tr>", "\n").replace("<br>", "\n").replace("&nbsp;", " ");
            text.remove( QRegExp("<[^>]*>") );
            return text.trimmed();
        };
        if( con ){
            if( c.has("show") ) in->showOnWire( con, c.flag("scope") );
            QString html = Inspector::wireReadout( con, nullptr, in->refRail() );
            return QJsonObject{ {"uid", con->getUid()}, {"ref", Inspector::refName( in->refRail() )},
                                {"text", plain( html )}, {"html", html} };
        }
        Component* comp = CliRefs::comp( c.pos[0] );
        if( !Inspector::supports( comp ) ) throw CliError( comp->getUid()+" has no live inspection" );
        if( c.has("show") ) in->showOn( comp, c.flag("scope") );
        QString html = Inspector::readout( comp );
        return QJsonObject{ {"uid", comp->getUid()}, {"enabled", comp->inspectOn()},
                            {"text", plain( html )}, {"html", html} };
    });

    add("read", "read <comp> [comp ...]", "Readout of components: meters, probes, LEDs, resistors (current, power), scripted cores and parts built on them (state), and pin voltages.",
        []( CliCtx& c ) -> QJsonValue
    {
        if( c.pos.isEmpty() ) throw CliError("missing component");
        requireSim();
        auto tagged = []( QJsonValue v ) -> QJsonValue {   // The value depends on the noise drawn
            if( !Cli::noiseSoFar() || !v.isObject() ) return v;
            QJsonObject o = v.toObject();
            o["noise"] = Cli::noiseJson();
            return o;
        };
        if( c.pos.size() == 1 ) return tagged( readComp( CliRefs::comp( c.pos.at(0) ) ) );
        QJsonArray list;
        for( QString ref : c.pos ) list.append( tagged( readComp( CliRefs::comp( ref ) ) ) );
        return list;
    });

    add("status", "status <comp> [--last N]",
        "States a part reports (scripted cores: component.setStatus; built-in parts: their operating state, docs/PART_STATES.md), now and every change since the start with its simulated time, "
        "oldest first, across all its blocks (up to 1000 per block). --last N keeps the N most recent changes.",
        []( CliCtx& c ) -> QJsonValue
    {
        Component* comp = CliRefs::comp( c.arg( 0, "component") );
        auto cores = statusCores( comp );
        StateLog* own = comp->stateLog();         // A built-in part's operating state
        if( cores.isEmpty() && !own ) throw CliError( comp->getUid()+" reports no state (no setStatus calls since the start, "
                                                      "or its Show State property is off)");
        QJsonArray now;
        QList<QPair<QString, ScriptCpu::StatusEvent>> events;
        if( own )
        {
            if( own->current().level >= 0 ) now.append( statusJson( "", own->current(), false ) );
            for( auto& e : own->history() ) events.append({ "", e });
        }
        for( auto& core : cores )
        {
            if( core.second->status().level >= 0 ) now.append( statusJson( core.first, core.second->status(), false ) );
            for( auto& e : core.second->statusHistory() ) events.append({ core.first, e });
        }
        std::stable_sort( events.begin(), events.end(),
                          []( const QPair<QString, ScriptCpu::StatusEvent>& a, const QPair<QString, ScriptCpu::StatusEvent>& b )
                          { return a.second.time < b.second.time; } );
        int last = c.has("last") ? c.opt("last").toInt() : 0;
        if( last > 0 && events.size() > last ) events = events.mid( events.size()-last );

        QJsonArray history;
        for( auto& e : events ) history.append( statusJson( e.first, e.second, true ) );
        return QJsonObject{ {"status", now}, {"history", history},
                            {"time", Cli::timeStr( Simulator::self()->circTime() )} };
    });

    add("log", "log [--since T] [--kind part|cap] [--comp C] [--last N]",
        "Event log of this run: part state changes (setStatus) and charge events of capacitors with \"Log charge\" on, "
        "as written to Messages, with simulated time (approx: seen at a screen frame). Includes the lines not shown "
        "there (repeating cycles, rate limit: shown false).",
        []( CliCtx& c ) -> QJsonValue
    {
        uint64_t since = c.has("since") ? Cli::parseTime( c.opt("since") ) : 0;
        QString kind = c.opt("kind"), comp = c.opt("comp");
        QJsonArray list;
        for( const EventLog::Event& e : EventLog::self()->events() )
        {
            if( e.time < since ) continue;
            if( !kind.isEmpty() && e.kind != kind ) continue;
            if( !comp.isEmpty() && e.comp != comp && e.uid != comp ) continue;
            list.append( QJsonObject{ {"time", Cli::timeStr( e.time )}, {"approx", e.approx}, {"comp", e.comp},
                                      {"kind", e.kind}, {"level", Component::statusLevelStr( e.level )},
                                      {"text", e.text}, {"shown", e.shown} } );
        }
        int last = c.has("last") ? c.opt("last").toInt() : 0;
        if( last > 0 && list.size() > last ) { QJsonArray tail; for( int i=list.size()-last; i<list.size(); ++i ) tail.append( list[i] ); list = tail; }
        return QJsonObject{ {"events", list}, {"time", Cli::timeStr( Simulator::self()->circTime() )} };
    });

    add("scope get", "scope get <comp>",
        "Display settings of an oscilloscope or logic analyzer: time/div, trigger, and per channel volts/div and positions.",
        []( CliCtx& c ) -> QJsonValue
    {
        Component* comp = CliRefs::comp( c.arg( 0, "oscilloscope or logic analyzer") );
        PlotBase* plot = dynamic_cast<PlotBase*>( comp );
        if( !plot ) throw CliError( comp->getUid()+" is not an oscilloscope or logic analyzer");
        return scopeSettings( plot );
    });

    add("scope set", "scope set <comp> [--timediv T] [--trigger CH|none] [--voltdiv V|a,b,c,d] [--voltpos V|a,b,c,d] "
        "[--timepos T|a,b,c,d] [--ch CH] [--autoscale CH|none] [--triglevel V|auto]",
        "Change display settings, as in the Expand panel. Channels are 0..3 (Pin0..Pin3). A single --voltdiv/--voltpos/--timepos "
        "value applies to --ch, or to all channels; a comma list sets each channel. --triglevel: trigger on a rising edge through "
        "V volts (hysteresis = the Filter setting), or auto (the middle of the last cycle). Example: scope set SCOPE --timediv 5ms --voltdiv 5 --trigger 0 --triglevel 2.5",
        []( CliCtx& c ) -> QJsonValue
    {
        Component* comp = CliRefs::comp( c.arg( 0, "oscilloscope or logic analyzer") );
        PlotBase* plot = dynamic_cast<PlotBase*>( comp );
        if( !plot ) throw CliError( comp->getUid()+" is not an oscilloscope or logic analyzer");
        Oscope*    osc = dynamic_cast<Oscope*>( plot );
        LAnalizer* la  = dynamic_cast<LAnalizer*>( plot );

        // Validate everything before changing anything
        uint64_t timeDiv = 0;
        if( c.has("timediv") ){
            timeDiv = Cli::parseTime( c.opt("timediv") );
            if( timeDiv == 0 ) throw CliError("--timediv must be > 0 (e.g. 5ms)");
        }
        int trigger = c.has("trigger") ? parseChannel( c.opt("trigger"), "--trigger") : -1;
        int autoSc  = c.has("autoscale") ? parseChannel( c.opt("autoscale"), "--autoscale") : -1;
        if( autoSc >= 0 && !osc ) throw CliError("--autoscale is only for the oscilloscope");
        bool setTrigLevel = c.has("triglevel");
        bool trigAuto = false;
        double trigLevel = 0;
        if( setTrigLevel ){
            if( !osc ) throw CliError("--triglevel is only for the oscilloscope");
            QString v = c.opt("triglevel").trimmed();
            if( v.toLower() == "auto") trigAuto = true;
            else trigLevel = Cli::parseNum( v, "triglevel");
        }

        QList<QPair<int,double>> voltDiv, voltPos;
        QList<QPair<int,int64_t>> timePos;
        if( c.has("voltdiv") ) for( auto& p : perChannel( c, "voltdiv") ){
            double v = Cli::parseNum( p.second, "voltdiv");
            if( v <= 0 ) throw CliError("--voltdiv must be > 0");
            voltDiv.append({ p.first, v });
        }
        if( c.has("voltpos") ){
            if( !osc ) throw CliError("--voltpos is only for the oscilloscope");
            for( auto& p : perChannel( c, "voltpos") ) voltPos.append({ p.first, Cli::parseNum( p.second, "voltpos") });
        }
        if( c.has("timepos") ) for( auto& p : perChannel( c, "timepos") ) timePos.append({ p.first, parseSignedTime( p.second ) });
        if( !c.has("timediv") && trigger < 0 && autoSc < 0 && !setTrigLevel && voltDiv.isEmpty() && voltPos.isEmpty() && timePos.isEmpty() )
            throw CliError("nothing to set (see: help scope set)");

        if( timeDiv ) plot->setTimeDiv( timeDiv );
        if( trigger >= 0 ) plot->setTrigger( trigger );
        if( osc ){
            if( autoSc >= 0 ) osc->setAutoSC( autoSc );
            if( setTrigLevel ){
                qDebug() << "[CLI] scope set" << comp->getUid() << "triglevel" << ( trigAuto ? QString("auto") : QString::number( trigLevel ) );
                if( !trigAuto ) osc->setTrigLevel( trigLevel );
                osc->setTrigAuto( trigAuto );
            }
            for( auto& p : voltDiv ) osc->setVoltDiv( p.first, p.second );
            for( auto& p : voltPos ) osc->setVoltPos( p.first, p.second );
            for( auto& p : timePos ) osc->setTimePos( p.first, p.second );
        }else if( la ){
            if( !voltDiv.isEmpty() ) la->setVolDiv( QString::number( voltDiv.first().second ) );
            if( !timePos.isEmpty() ) la->setTimePos( timePos.first().second );
        }
        Circuit::self()->setChanged();
        comp->update();
        return scopeSettings( plot );
    });

    add("scope data", "scope data <comp> [--ch N] [--last TIME | --from TIME --to TIME] [--max N]",
        "Samples captured by an oscilloscope or logic analyzer: [time_s, value] per channel (a value holds until the next sample). "
        "--last keeps the end of the run; --from and --to (simulation times, either one alone) keep that window. "
        "Over --max (default 2000) the span is cut into --max/4 buckets, the same for every channel, each giving its first, lowest, highest and last sample.",
        []( CliCtx& c ) -> QJsonValue
    {
        Component* comp = CliRefs::comp( c.arg( 0, "oscilloscope or logic analyzer") );
        PlotBase* plot = dynamic_cast<PlotBase*>( comp );
        if( !plot ) throw CliError( comp->getUid()+" is not an oscilloscope or logic analyzer");

        // An option this command does not know was ignored: --from 0 --last 2.5ms gave the end of
        // the run (create-circuit #873)
        for( QString k : c.opts.keys() )
            if( k != "ch" && k != "last" && k != "max" && k != "from" && k != "to" )
                throw CliError("scope data has no --"+k+" (valid: --ch, --last, --from, --to, --max)");
        if( c.has("last") && ( c.has("from") || c.has("to") ) )
            throw CliError("scope data: --last is the end of the run; give a window with --from and --to instead");
        int onlyCh = c.has("ch") ? (int)Cli::parseNum( c.opt("ch"), "--ch") : -1;
        int maxPts = c.has("max") ? (int)Cli::parseNum( c.opt("max"), "--max") : 2000;
        uint64_t now = Simulator::self()->isRunning() ? Simulator::self()->circTime() : 0;
        uint64_t from = 0;
        if( c.has("last") ){
            uint64_t span = Cli::parseTime( c.opt("last") );
            from = ( now > span ) ? now-span : 0;
        }
        if( c.has("from") ) from = Cli::parseTime( c.opt("from") );
        uint64_t upTo = now;                              // 0: no end
        if( c.has("to") ){
            uint64_t to = Cli::parseTime( c.opt("to") );
            if( to <= from ) throw CliError("scope data: --to must be later than --from");
            if( !upTo || to < upTo ) upTo = to;
        }
        // Every channel's samples in the window, oldest first
        struct Chan { int ch; DataChannel* dc; QVector<double> vals; QVector<uint64_t> times; QVector<int> order; };
        QList<Chan> chans;
        uint64_t tMin = std::numeric_limits<uint64_t>::max(), tMax = 0;
        bool thin = false;
        for( int ch=0; ch<plot->numChannels(); ++ch )
        {
            if( onlyCh >= 0 && ch != onlyCh ) continue;
            DataChannel* dc = plot->channel( ch );
            if( !dc ) continue;
            Chan k{ ch, dc, dc->buffer(), dc->times(), {} };   // Copies: snapshot of the ring buffer
            int size = qMin( k.vals.size(), k.times.size() );
            int newest = dc->bufferIndex();
            for( int j=1; j<=size; ++j ){
                int i = ( newest+j ) % size;
                if( k.times[i] == 0 || k.times[i] < from || ( upTo && k.times[i] > upTo ) ) continue;
                k.order.append( i );
            }
            if( !k.order.isEmpty() ){
                tMin = qMin( tMin, k.times[k.order.first()] );
                tMax = qMax( tMax, k.times[k.order.last()] );
            }
            if( maxPts > 0 && k.order.size() > maxPts ) thin = true;
            chans.append( k );
        }
        // Thinning (more samples than --max): the time span is cut into maxPts/4 buckets, the same
        // for every channel, and each bucket gives its first, earliest lowest, earliest highest
        // and last sample, at their own instants. Peaks survive, an edge keeps its instant (the
        // earliest sample at the new level) and both levels, and channels stay comparable; taking
        // every Nth sample missed peaks and picked different instants per channel (#256, #202).
        int buckets = qMax( 1, maxPts/4 );
        double width = ( thin && tMax > tMin ) ? double( tMax-tMin )/buckets : 0;

        QJsonArray channels;
        uint64_t first = 0;                              // Oldest sample returned
        for( Chan& k : chans )
        {
            QJsonArray samples;
            auto put = [&]( int i ){ samples.append( QJsonArray{ (double)k.times[i]/1e12, k.vals[i] } ); };
            if( !k.order.isEmpty() && ( !first || k.times[k.order[0]] < first ) ) first = k.times[k.order[0]];

            if( !thin || k.order.size() <= maxPts || width <= 0 ) for( int i : k.order ) put( i );
            else{
                int j = 0, n = k.order.size();
                while( j < n ){
                    int b = qMin( buckets-1, int( ( k.times[k.order[j]]-tMin )/width ) );
                    int f = j, lo = j, hi = j;
                    while( j < n && qMin( buckets-1, int( ( k.times[k.order[j]]-tMin )/width ) ) == b ){
                        if( k.vals[k.order[j]] < k.vals[k.order[lo]] ) lo = j;   // Earliest lowest
                        if( k.vals[k.order[j]] > k.vals[k.order[hi]] ) hi = j;   // Earliest highest
                        ++j;
                    }
                    int pick[4] = { f, lo, hi, j-1 };     // First, extremes, last: in time order, once each
                    std::sort( pick, pick+4 );
                    for( int q=0; q<4; ++q ) if( q == 0 || pick[q] != pick[q-1] ) put( k.order[pick[q]] );
                }
            }
            QJsonObject co{
                {"channel",   k.ch },
                {"connected", k.dc->connected() },
                {"samples",   samples } };
            if( !k.order.isEmpty() ) co["oldest"] = (double)k.times[k.order.first()]/1e12;
            channels.append( co );
        }
        QJsonObject r{ {"uid", comp->getUid() }, {"time", (double)now/1e12 }, {"channels", channels } };
        if( Oscope* osc = dynamic_cast<Oscope*>( plot ) )
            r["sampleSlot"] = (double)( osc->timeDiv()*10/50000 )/1e12;  // Resolution: set by time/div
        if( thin ) r["thinned"] = QJsonObject{ {"buckets", buckets }, {"bucket", width/1e12 },
                                               {"note", "each bucket gives its first, lowest, highest and last sample; a larger --max gives finer buckets"} };
        if( first && Cli::noiseDuring( first, now ? now : Simulator::self()->circTime() ) )
            r["noise"] = Cli::noiseJson();              // Samples taken with noise active
        return r;
    });

    //--- Interact ------------------------------------------------------------

    add("ui controls", "ui controls <comp>", "Buttons, switches and dials of a component, with their state.",
        []( CliCtx& c ) -> QJsonValue
    {
        return compControls( CliRefs::comp( c.arg( 0, "component") ) );
    });

    add("ui press", "ui press <comp> [index]", "Press and hold a button (until ui release).",
        []( CliCtx& c ) -> QJsonValue
    {
        Component* comp = CliRefs::comp( c.arg( 0, "component") );
        QAbstractButton* b = control( comp, c.argOr( 1, ""), true ).button;
        b->setDown( true );
        emit b->pressed();
        return compControls( comp );
    });

    add("ui release", "ui release <comp> [index]", "Release a pressed button.",
        []( CliCtx& c ) -> QJsonValue
    {
        Component* comp = CliRefs::comp( c.arg( 0, "component") );
        QAbstractButton* b = control( comp, c.argOr( 1, ""), true ).button;
        bool wasDown = b->isDown();
        b->setDown( false );
        // In Qt's order for a mouse click: toggle a checkable button, then released, then clicked.
        // A toggle switch toggles on release (create-circuit #170); a Push unchecks itself in its
        // released handler, which toggling after it undid: the Push stayed "held" and came up
        // pressed after sim stop (create-circuit #274)
        bool click = wasDown && b->isCheckable();
        if( click ) b->toggle();
        emit b->released();
        if( click ) emit b->clicked( b->isChecked() );
        return compControls( comp );
    });


    add("ui set", "ui set <comp> [index] <on|off>", "Set a switch/toggle to a state.",
        []( CliCtx& c ) -> QJsonValue
    {
        Component* comp = CliRefs::comp( c.arg( 0, "component") );
        QString state = c.pos.last().toLower();
        QString idx = c.pos.size() > 2 ? c.pos.at( 1 ) : "";
        if( c.pos.size() < 2 ) throw CliError("missing state: on or off");
        bool on;
        if     ( state == "on"  || state == "1" || state == "true"  || state == "closed" ) on = true;
        else if( state == "off" || state == "0" || state == "false" || state == "open"   ) on = false;
        else throw CliError("state must be on or off");

        QAbstractButton* b = control( comp, idx, true ).button;
        if( !b->isCheckable() ) throw CliError("control is a momentary button: use ui press / ui release");
        if( b->isChecked() != on ) b->click();
        return compControls( comp );
    });

    add("ui dial", "ui dial <comp> [index] <value|N%>", "Set a dial or slider (raw value or percentage of its range).",
        []( CliCtx& c ) -> QJsonValue
    {
        Component* comp = CliRefs::comp( c.arg( 0, "component") );
        if( c.pos.size() < 2 ) throw CliError("missing value");
        QString val = c.pos.last();
        QString idx = c.pos.size() > 2 ? c.pos.at( 1 ) : "";
        QAbstractSlider* s = control( comp, idx, false ).slider;

        int v;
        if( val.endsWith('%') ){
            double pct = Cli::parseNum( val.chopped( 1 ), "percentage");
            v = qRound( s->minimum() + ( s->maximum()-s->minimum() )*pct/100.0 );
        }
        else v = (int)Cli::parseNum( val, "value");
        if( v < s->minimum() || v > s->maximum() )
            throw CliError( QString("value out of range %1..%2").arg( s->minimum() ).arg( s->maximum() ) );
        s->setValue( v );
        return compControls( comp );
    });

    add("ui key", "ui key <char> [down|up|tap]", "Send a keyboard key to the circuit (for key-bound switches/buttons).",
        []( CliCtx& c ) -> QJsonValue
    {
        QString key = c.arg( 0, "key");
        if( key.size() != 1 ) throw CliError("key must be a single character");
        QString action = c.argOr( 1, "tap").toLower();
        Circuit* circ = Circuit::self();
        if     ( action == "down" ) emit circ->keyEvent( key, true );
        else if( action == "up"   ) emit circ->keyEvent( key, false );
        else if( action == "tap"  ) { emit circ->keyEvent( key, true ); emit circ->keyEvent( key, false ); }
        else throw CliError("action must be down, up or tap");
        return "ok";
    });
}
