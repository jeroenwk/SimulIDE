/***************************************************************************
 *   Scenarios (specs/scenarios.md)                                        *
 ***( see copyright.txt file at root folder )*******************************/

#include <QDomDocument>
#include <QDebug>

#include "scenarios.h"
#include "circuit.h"
#include "circuitwidget.h"
#include "component.h"
#include "simulator.h"
#include "utils.h"

static const char* kUndoId = "__scenarios__";

Scenarios::Scenarios( QObject* parent )
         : QObject( parent )
{}

Scenarios* Scenarios::self()
{
    Circuit* circ = Circuit::self();
    return circ ? circ->scenarios() : nullptr;
}

// What a scenario captures: the state of every on-screen control, by the property it is
// saved in: a switch's position, a DIP switch's and a rotary switch's, a source's on / off
// and run buttons, the value a dial sets. Disabled parts are kept as a list of their own
QStringList Scenarios::controlProps()
{
    return { "Toggled", "State", "Position", "Out", "Running", "Value_Ohm", "Value_Volt", "Value_Amp" };
}

QList<Component*> Scenarios::parts()
{
    QList<Component*> list;
    for( Component* c : *Circuit::self()->compList() )
        if( !c->parentItem() && c->itemType() != "Node" ) list.append( c );
    return list;
}

int Scenarios::indexOf( const QString& name )
{
    for( int i=0; i<m_list.size(); ++i ) if( m_list.at( i ).name == name ) return i;
    return -1;
}

Scenario Scenarios::capture( const QString& name, const QString& desc )
{
    Scenario s;
    s.name = name;
    s.desc = desc;
    QStringList props = controlProps();
    for( Component* c : parts() )
    {
        for( const QString& p : props )
            if( c->property( p ) ) s.settings.append({ c->getUid(), p, c->getPropStr( p ) });
        if( c->isDisabled() ) s.disabled.append( c->getUid() );
    }
    return s;
}

void Scenarios::edited( const QString& undoXml )
{
    if( Circuit* circ = Circuit::self() ) circ->saveCompChange( kUndoId, "scenarios", undoXml );
    emit changed();
}

QString Scenarios::save( const QString& name, const QString& desc )
{
    QString n = name.trimmed();
    if( n.isEmpty() ) return "";
    QString undo = toXml();
    int i = indexOf( n );
    if( i >= 0 ){
        QString d = desc.isEmpty() ? m_list.at( i ).desc : desc;   // An update keeps its description
        m_list[i] = capture( n, d );
    }
    else m_list.append( capture( n, desc ) );
    edited( undo );
    qInfo().noquote() << tr("Scenario %1 saved (%2 settings, %3 disabled parts)")
                         .arg( n ).arg( m_list.at( indexOf( n ) ).settings.size() ).arg( m_list.at( indexOf( n ) ).disabled.size() );
    return n;
}

QString Scenarios::apply( const QString& name )
{
    int i = indexOf( name );
    if( i < 0 ) return "";
    Scenario s = m_list.at( i );
    Circuit* circ = Circuit::self();

    // What changes, before touching anything
    struct Change { Component* comp; QString prop; QString value; };
    QList<Change> todo;
    QList<Component*> all = parts();
    for( const ScenarioSetting& st : s.settings )
    {
        Component* c = nullptr;
        for( Component* p : all ) if( p->getUid() == st.comp ){ c = p; break; }
        if( !c || !c->property( st.prop ) ) continue;              // Deleted since
        if( c->getPropStr( st.prop ) != st.value ) todo.append({ c, st.prop, st.value });
    }
    for( Component* c : all )
    {
        bool want = s.disabled.contains( c->getUid() );
        if( c->isDisabled() != want ) todo.append({ c, "Disabled", want ? "true" : "" });
    }
    if( todo.isEmpty() ){
        QString msg = tr("Scenario %1: nothing to change").arg( name );
        qInfo().noquote() << msg;
        return msg;
    }
    Simulator* sim = Simulator::self();
    if( sim && ( sim->isRunning() || sim->isPaused() ) ) CircuitWidget::self()->powerCircOff();   // Wiring and sources change

    circ->beginUndoStep();
    QStringList labels;
    for( const Change& ch : todo )
    {
        circ->addCompChange( ch.comp->getUid(), ch.prop, ch.comp->getPropStr( ch.prop ) );
        if( ch.prop == "Disabled" ) ch.comp->setDisabled( ch.value == "true" );
        else                        ch.comp->setPropStr( ch.prop, ch.value );
        if( !labels.contains( ch.comp->idLabel() ) ) labels << ch.comp->idLabel();
    }
    circ->calcCircuitChanges();
    circ->endCircuitBatch();
    circ->setChanged();
    circ->update();
    emit changed();
    QString msg = tr("Scenario %1 applied: %2 changed").arg( name, labels.join(", ") );
    qInfo().noquote() << msg;
    return msg;
}

bool Scenarios::rename( const QString& name, const QString& newName )
{
    int i = indexOf( name );
    QString n = newName.trimmed();
    if( i < 0 || n.isEmpty() || ( n != name && indexOf( n ) >= 0 ) ) return false;
    QString undo = toXml();
    m_list[i].name = n;
    edited( undo );
    return true;
}

bool Scenarios::setDesc( const QString& name, const QString& desc )
{
    int i = indexOf( name );
    if( i < 0 ) return false;
    QString undo = toXml();
    m_list[i].desc = desc;
    edited( undo );
    return true;
}

bool Scenarios::edit( const QString& name, const QString& newName, const QString& desc )
{
    int i = indexOf( name );
    QString n = newName.trimmed();
    if( i < 0 || n.isEmpty() || ( n != name && indexOf( n ) >= 0 ) ) return false;
    if( n == name && desc == m_list.at( i ).desc ) return true;   // Nothing changed: no undo step
    QString undo = toXml();
    m_list[i].name = n;
    m_list[i].desc = desc;
    edited( undo );
    return true;
}

bool Scenarios::remove( const QString& name )
{
    int i = indexOf( name );
    if( i < 0 ) return false;
    QString undo = toXml();
    m_list.removeAt( i );
    edited( undo );
    return true;
}

bool Scenarios::move( const QString& name, int delta )
{
    int i = indexOf( name );
    int j = i+delta;
    if( i < 0 || j < 0 || j >= m_list.size() ) return false;
    QString undo = toXml();
    m_list.move( i, j );
    edited( undo );
    return true;
}

QList<Scenarios::Row> Scenarios::rows( const Scenario& s )
{
    QList<Row> list;
    QList<Component*> all = parts();
    for( const ScenarioSetting& st : s.settings )
    {
        Component* c = nullptr;
        for( Component* p : all ) if( p->getUid() == st.comp ){ c = p; break; }
        QString now = c && c->property( st.prop ) ? c->getPropStr( st.prop ) : tr("(deleted)");
        list.append({ c ? c->idLabel() : st.comp, st.prop, st.value, now });
    }
    for( Component* c : all )   // Only parts disabled in the scenario or now
    {
        bool want = s.disabled.contains( c->getUid() );
        if( want || c->isDisabled() )
            list.append({ c->idLabel(), "Fitted", want ? "no" : "yes", c->isDisabled() ? "no" : "yes" });
    }
    return list;
}

bool Scenarios::matches( const Scenario& s )
{
    return differences( s ).isEmpty();
}

QStringList Scenarios::differences( const Scenario& s )
{
    QStringList diffs;
    QList<Component*> all = parts();
    for( const ScenarioSetting& st : s.settings )
    {
        for( Component* c : all )
        {
            if( c->getUid() != st.comp ) continue;
            if( c->property( st.prop ) && c->getPropStr( st.prop ) != st.value )
                diffs << c->idLabel()+": "+st.prop+" "+c->getPropStr( st.prop )+" → "+st.value;
            break;
        }
    }
    for( Component* c : all )
    {
        bool want = s.disabled.contains( c->getUid() );
        if( c->isDisabled() != want ) diffs << c->idLabel()+": "+( want ? "fitted → disabled" : "disabled → fitted" );
    }
    return diffs;
}

// ----- XML ----------------------------------------------------------------------

static QString esc( QString s )
{
    return s.replace("&","&amp;").replace("\"","&quot;").replace("<","&lt;").replace(">","&gt;").replace("\n","&#10;");
}

QString Scenarios::toXml()
{
    if( m_list.isEmpty() ) return "";
    QString x = "\n<scenarios>\n";
    for( const Scenario& s : m_list )
    {
        x += "<scenario name=\""+esc( s.name )+"\" desc=\""+esc( s.desc )+"\" disabled=\""+esc( s.disabled.join(",") )+"\">\n";
        for( const ScenarioSetting& st : s.settings )
            x += "  <set comp=\""+esc( st.comp )+"\" prop=\""+esc( st.prop )+"\" value=\""+esc( st.value )+"\"/>\n";
        x += "</scenario>\n";
    }
    return x+"</scenarios>\n";
}

void Scenarios::restoreXml( const QString& xml )
{
    m_list.clear();
    QDomDocument dom;
    if( !xml.trimmed().isEmpty() && dom.setContent( xml ) )
    {
        QDomElement root = dom.documentElement();
        for( QDomElement e = root.firstChildElement("scenario"); !e.isNull(); e = e.nextSiblingElement("scenario") )
        {
            Scenario s;
            s.name = e.attribute("name");
            s.desc = e.attribute("desc");
            s.disabled = e.attribute("disabled").split(",", QString::SkipEmptyParts );
            for( QDomElement st = e.firstChildElement("set"); !st.isNull(); st = st.nextSiblingElement("set") )
                s.settings.append({ st.attribute("comp"), st.attribute("prop"), st.attribute("value") });
            if( !s.name.isEmpty() ) m_list.append( s );
        }
    }
    emit changed();
}

void Scenarios::fromDoc( const QString& doc )
{
    int start = doc.indexOf("<scenarios>");
    int end   = doc.indexOf("</scenarios>", start );
    if( start < 0 || end < 0 ){ clear(); return; }
    restoreXml( doc.mid( start, end+12-start ) );
}

void Scenarios::clear()
{
    m_list.clear();
    emit changed();
}
