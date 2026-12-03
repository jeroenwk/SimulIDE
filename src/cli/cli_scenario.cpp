/***************************************************************************
 *   CLI: scenarios (specs/scenarios.md)                                   *
 ***( see copyright.txt file at root folder )*******************************/

#include <QJsonArray>
#include <QJsonObject>

#include "cliapi.h"
#include "circuit.h"
#include "scenarios.h"

namespace
{
Scenarios* scen()
{
    Scenarios* s = Scenarios::self();
    if( !s ) throw CliError("no circuit");
    return s;
}

QJsonObject scenJson( Scenarios* s, const Scenario& sc, bool detail )
{
    QJsonObject o{ {"name", sc.name}, {"desc", sc.desc}, {"settings", sc.settings.size()},
                   {"disabled", QJsonArray::fromStringList( sc.disabled )} };
    QStringList diffs = s->differences( sc );
    o["active"] = diffs.isEmpty();
    if( detail ){
        QJsonArray sets;
        for( const ScenarioSetting& st : sc.settings )
            sets.append( QJsonObject{ {"comp", st.comp}, {"prop", st.prop}, {"value", st.value} } );
        o["set"] = sets;
        o["differences"] = QJsonArray::fromStringList( diffs );
    }
    return o;
}

QString nameArg( CliCtx& c, int i=0 )
{
    QString n = c.arg( i, "scenario name");
    if( scen()->indexOf( n ) < 0 ) throw CliError("no scenario "+n+" (scenario list)");
    return n;
}
}

void CliApi::registerScenario()
{
    add("scenario list", "scenario list",
        "The circuit's scenarios (specs/scenarios.md): name, description, settings, disabled parts, "
        "active (the circuit is in it now).",
        []( CliCtx& ) -> QJsonValue
    {
        Scenarios* s = scen();
        QJsonArray a;
        for( const Scenario& sc : s->list() ) a.append( scenJson( s, sc, false ) );
        return QJsonObject{ {"scenarios", a} };
    });

    add("scenario save", "scenario save <name> [--desc TEXT]",
        "Save the circuit's control settings now as a scenario: every switch position, source on / off "
        "and run, DIP and rotary position, dial value (Toggled State Position Out Running Value_Ohm "
        "Value_Volt Value_Amp) and the disabled parts. Replaces a scenario of that name (keeping its "
        "description unless --desc is given). One undo step; saved with the circuit.",
        []( CliCtx& c ) -> QJsonValue
    {
        Scenarios* s = scen();
        QString n = s->save( c.arg( 0, "scenario name"), c.opt("desc") );
        if( n.isEmpty() ) throw CliError("empty name");
        return scenJson( s, s->list().at( s->indexOf( n ) ), false );
    });

    add("scenario apply", "scenario apply <name>",
        "Set the parts as the scenario has them: switches, sources, dials, and every part disabled or "
        "fitted as listed. A running simulation is switched off first. One undo step.",
        []( CliCtx& c ) -> QJsonValue
    {
        QString n = nameArg( c );
        QString msg = scen()->apply( n );
        return QJsonObject{ {"message", msg} };
    });

    add("scenario show", "scenario show <name>",
        "A scenario's settings, and what applying it would change now (differences).",
        []( CliCtx& c ) -> QJsonValue
    {
        Scenarios* s = scen();
        return scenJson( s, s->list().at( s->indexOf( nameArg( c ) ) ), true );
    });

    add("scenario rename", "scenario rename <name> <new name>", "Rename a scenario. One undo step.",
        []( CliCtx& c ) -> QJsonValue
    {
        QString n = nameArg( c );
        if( !scen()->rename( n, c.arg( 1, "new name") ) ) throw CliError("the new name is empty or taken");
        return QJsonObject{ {"renamed", c.arg( 1, "new name")} };
    });

    add("scenario desc", "scenario desc <name> <text>", "Set a scenario's description. One undo step.",
        []( CliCtx& c ) -> QJsonValue
    {
        QString n = nameArg( c );
        scen()->setDesc( n, c.pos.mid( 1 ).join(" ") );
        return QJsonObject{ {"name", n}, {"desc", c.pos.mid( 1 ).join(" ")} };
    });

    add("scenario move", "scenario move <name> up|down", "Move a scenario in the list. One undo step.",
        []( CliCtx& c ) -> QJsonValue
    {
        QString n = nameArg( c );
        QString d = c.arg( 1, "up|down");
        if( d != "up" && d != "down" ) throw CliError("up or down");
        scen()->move( n, d == "up" ? -1 : 1 );
        return QJsonObject{ {"name", n} };
    });

    add("scenario delete", "scenario delete <name>", "Delete a scenario. One undo step.",
        []( CliCtx& c ) -> QJsonValue
    {
        QString n = nameArg( c );
        scen()->remove( n );
        return QJsonObject{ {"deleted", n} };
    });
}
