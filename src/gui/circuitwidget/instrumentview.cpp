/***************************************************************************
 *   Instruments on the canvas: show or hide them with their leads         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QSettings>
#include <QSet>

#include "instrumentview.h"
#include "mainwindow.h"
#include "circuitwidget.h"
#include "circuit.h"
#include "component.h"
#include "connector.h"
#include "connectorline.h"
#include "tunnel.h"
#include "node.h"
#include "pin.h"

InstrumentView* InstrumentView::self()
{
    static InstrumentView* view = new InstrumentView();
    return view;
}

InstrumentView::InstrumentView()
{
    m_shown = MainWindow::self()->settings()->value("Circuit/showInstruments", true ).toBool();
}

void InstrumentView::setShown( bool show )
{
    if( show == m_shown ) return;
    m_shown = show;
    CircuitWidget::self()->syncInstruments( show );    // Toolbar button
    MainWindow::self()->settings()->setValue("Circuit/showInstruments", show );
    apply();
}

bool InstrumentView::isInstrument( Component* comp )
{
    if( !comp ) return false;
    QString t = comp->itemType();
    return t == "Oscope" || t == "LAnalizer" || t == "Voltimeter" || t == "FreqMeter" || t == "Probe";
}

static Component* otherEnd( Connector* con, Pin* pin )
{
    Pin* o = ( con->startPin() == pin ) ? con->endPin() : con->startPin();
    return o ? o->component() : nullptr;
}

// Does the wire from this pin reach a Terminal, through junctions only (no parts)?
static bool reachesTerminal( Pin* pin )
{
    QList<Pin*> todo{ pin };
    QSet<Pin*> seen{ pin };
    while( !todo.isEmpty() )
    {
        Pin* p = todo.takeFirst();
        Connector* con = p->connector();
        if( !con ) continue;
        Pin* o = ( con->startPin() == p ) ? con->endPin() : con->startPin();
        if( !o || seen.contains( o ) ) continue;
        seen.insert( o );
        Component* c = o->component();
        if( !c ) continue;
        if( c->itemType() == "Terminal" ) return true;
        if( c->itemType() == "Node" )
            for( Pin* np : c->getPins() )
                if( np && !seen.contains( np ) ){ seen.insert( np ); todo.append( np ); }
        if( seen.size() > 200 ) break;
    }
    return false;
}

bool InstrumentView::isTestGear( Component* comp )
{
    // Only sources: a part between two terminals (a resistor, a filter) is the circuit itself
    static const QSet<QString> sources{ "WaveGen", "FixedVolt", "VoltSource", "CurrSource", "Battery",
                                        "Clock", "Rail", "NoiseSource" };
    if( !comp || !sources.contains( comp->itemType() ) ) return false;
    for( Pin* pin : comp->getPins() )
        if( pin && pin->connector() && reachesTerminal( pin ) ) return true;
    return false;
}

bool InstrumentView::gearWire( Connector* con )
{
    for( Pin* pin : { con->startPin(), con->endPin() } )
        if( pin && isTestGear( pin->component() ) ) return true;
    return false;
}

bool InstrumentView::onlyLeads( Component* comp )
{
    // A ground or rail that only an instrument uses (the scope's ground, a meter's COM), or
    // only test gear (a generator's return)
    QString t = comp->itemType();
    if( t != "Ground" && t != "Rail" ) return false;
    bool any = false;
    for( Pin* pin : comp->getPins() )
    {
        Connector* con = pin ? pin->connector() : nullptr;
        if( !con ) continue;
        if( !con->leadPin() && !gearWire( con ) ) return false;
        any = true;
    }
    return any;
}

void InstrumentView::apply( bool shown )
{
    Circuit* circ = Circuit::self();
    if( !circ ) return;

    for( Component* comp : *circ->compList() )
    {
        bool lead = isInstrument( comp );
        if( !lead ){
            Tunnel* tunnel = dynamic_cast<Tunnel*>( comp );
            lead = tunnel && tunnel->leadPin();
        }
        if( !lead ) lead = isTestGear( comp );
        if( !lead ) lead = onlyLeads( comp );
        if( lead ) comp->setVisible( shown );
    }
    for( Connector* con : *circ->conList() )
    {
        if( !con->leadPin() && !gearWire( con ) ) continue;
        for( ConnectorLine* line : *con->lineList() ) line->setVisible( shown );
    }
    circ->update();        // Junction dots check their wires when painted
}
