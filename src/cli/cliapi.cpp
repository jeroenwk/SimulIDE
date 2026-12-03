/***************************************************************************
 *   SimulIDE command line control interface                              *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QCoreApplication>
#include <QDebug>
#include <QRegularExpression>
#include <QTimer>
#include <QDir>
#include <QFileInfo>

#include "cliapi.h"
#include "simhistory.h"
#include <QSet>
#include "simulator.h"

CliApi* CliApi::m_pSelf = nullptr;

//----------------------------------------------------------------------------
// CliPending / CliCtx

void CliPending::ok( QJsonValue result )
{
    if( !m_send ) return;
    auto send = m_send;
    m_send = nullptr;
    send( true, result, "" );
}

void CliPending::fail( QString error )
{
    if( !m_send ) return;
    auto send = m_send;
    m_send = nullptr;
    send( false, QJsonValue(), error );
}

QString CliCtx::arg( int i, QString name )
{
    if( i >= pos.size() ) throw CliError("missing argument: "+name );
    return pos.at( i );
}

QString CliCtx::opt( QString key, QString def )
{
    if( !opts.contains( key ) ) return def;
    QJsonValue v = opts.value( key );
    if( v.isString() ) return v.toString();
    if( v.isDouble() ) return QString::number( v.toDouble() );
    if( v.isBool()   ) return v.toBool() ? "true" : "false";
    return def;
}

bool CliCtx::flag( QString key )
{
    if( !opts.contains( key ) ) return false;
    QJsonValue v = opts.value( key );
    if( v.isBool() ) return v.toBool();
    QString s = v.toVariant().toString().toLower();
    return !( s == "false" || s == "0" || s == "no" || s == "off" );
}

CliPendingPtr CliCtx::defer()
{
    if( !m_pending ) m_pending = std::make_shared<CliPending>();
    return m_pending;
}

//----------------------------------------------------------------------------
// Helpers

namespace Cli
{
uint64_t parseTime( QString t )
{
    static const QRegularExpression re("^\\s*([0-9]*\\.?[0-9]+(?:[eE][-+]?[0-9]+)?)\\s*(ps|ns|us|µs|ms|s)?\\s*$");
    QRegularExpressionMatch m = re.match( t );
    if( !m.hasMatch() ) throw CliError("invalid time: "+t+" (examples: 500us, 10ms, 1s)");

    double val = m.captured(1).toDouble();
    QString unit = m.captured(2);
    double mult = 1e12;                     // Default: seconds
    if     ( unit == "ps" ) mult = 1;
    else if( unit == "ns" ) mult = 1e3;
    else if( unit == "us" || unit == "µs" ) mult = 1e6;
    else if( unit == "ms" ) mult = 1e9;
    return (uint64_t)( val*mult + 0.5 );
}

QString timeStr( uint64_t ps )
{
    double s = (double)ps/1e12;
    if( s >= 1    ) return QString::number( s )+" s";
    if( s >= 1e-3 ) return QString::number( s*1e3 )+" ms";
    if( s >= 1e-6 ) return QString::number( s*1e6 )+" us";
    if( s >= 1e-9 ) return QString::number( s*1e9 )+" ns";
    return QString::number( ps )+" ps";
}

double parseNum( QString v, QString what )
{
    bool ok = false;
    double d = v.toDouble( &ok );
    if( !ok ) throw CliError("invalid number for "+what+": "+v );
    return d;
}

QString setSimSpeed( uint64_t psPerSec, uint64_t stepSize, bool keepStep )
{
    Simulator* sim = Simulator::self();
    if( psPerSec < 1 ) psPerSec = 1;
    if( stepSize == 0 ) stepSize = sim->stepSize();
    if( stepSize < 1 ) stepSize = 1;

    auto pct = []( uint64_t ps ){ return QString::number( 100.0*(double)ps/1e12, 'g', 6 )+" %"; };
    QString note;
    const uint64_t asked = stepSize;
    const uint64_t askedPs = psPerSec;

    if( keepStep && psPerSec/stepSize >= 1000000000 ) // Keep the step: lower the speed to 1e8 steps/s
    {
        psPerSec = stepSize*100000000;
        note = "speed lowered from "+pct( askedPs )+" to "+pct( psPerSec )+" so a "+timeStr( stepSize )
              +" step stays under 1e9 steps per second";
    }
    uint64_t stepsPS = psPerSec/stepSize;
    while( stepsPS >= 1000000000 ) { stepsPS /= 1000; stepSize *= 1000; }
    while( stepsPS == 0 && stepSize >= 1000 ) { stepSize /= 1000; stepsPS = psPerSec/stepSize; }
    if( stepsPS == 0 ) stepsPS = 1;

    if( stepSize != asked )
        note = "step size changed from "+timeStr( asked )+" to "+timeStr( stepSize )+": "+pct( psPerSec )
              +( stepSize > asked ? " at a "+timeStr( asked )+" step would need 1e9 or more steps per second"
                                  : " is less than one "+timeStr( asked )+" step per second" )
              +" (settings set stepSize keeps the step and lowers the speed instead)";

    qDebug() << "[cli:speed] asked" << pct( askedPs ) << timeStr( asked ) << ( keepStep ? "(keep step)" : "" )
             << "-> set" << pct( psPerSec ) << timeStr( stepSize ) << stepsPS << "steps/s"
             << ( note.isEmpty() ? "" : "note: "+note );

    sim->setStepSize( stepSize );
    sim->setStepsPerSec( stepsPS );
    sim->setPsPerSec( psPerSec );
    return note;
}

static int s_runGeneration = 0;
int  runGeneration() { return s_runGeneration; }
void cancelRuns()    { ++s_runGeneration; }

void pollUntil( std::function<bool()> fn, int ms )
{
    QTimer* timer = new QTimer();
    QObject::connect( timer, &QTimer::timeout, [timer, fn]()
    {
        bool finished = true;
        try { finished = fn(); }
        catch( ... ) { finished = true; }
        if( finished ){ timer->stop(); timer->deleteLater(); }
    });
    timer->start( ms );
}
}

//----------------------------------------------------------------------------
// CliApi

CliApi::CliApi()
{
    m_pSelf = this;
    m_capturing = false;
    m_headless  = false;

    registerCore();
    registerCircuit();
    registerEdit();
    registerMeasure();
    registerSim();
    registerAverage();
    registerI2c();
    registerScript();
    registerMcu();
    registerEditor();
    registerSettings();
    registerView();
    registerKbd();
    registerTrigger();
    registerParts();
    registerScenario();
}
CliApi::~CliApi(){ m_pSelf = nullptr; }

void CliApi::add( QString name, QString usage, QString help, CliHandler fn )
{
    m_cmds[name] = { name, usage, help, fn };
}

QString CliApi::resolvePath( QString path )
{
    if( path.isEmpty() ) return path;
    if( path.startsWith("~/") ) path = QDir::homePath()+path.mid( 1 );
    QFileInfo fi( path );
    if( fi.isRelative() && !m_cwd.isEmpty() ) fi = QFileInfo( QDir( m_cwd ), path );
    return fi.absoluteFilePath();
}

void CliApi::addMessage( QString msg )
{
    msg = msg.trimmed();
    if( msg.isEmpty() ) return;
    if( !m_messages.contains( msg ) ) m_messages.append( msg );
}

bool CliApi::parseArgv( QJsonArray argv, QString& cmd, CliCtx& ctx, QString& error )
{
    QStringList tokens;
    for( QJsonValue v : argv ) tokens.append( v.toVariant().toString() );

    if( tokens.isEmpty() ) { error = "no command given (try: help)"; return false; }

    int start = 1;
    if( tokens.size() > 1 && m_cmds.contains( tokens.at(0)+" "+tokens.at(1) ) )
    {
        cmd = tokens.at(0)+" "+tokens.at(1);
        start = 2;
    }
    else cmd = tokens.at(0);

    // Options that never take a value (so a following positional is not consumed)
    static const QStringList boolFlags = {"discard","hex","peek","cr","lf","crlf","rx","tx","all","add","none","back","pause","keyframe","until-trigger"};

    bool optsEnded = false;
    for( int i=start; i<tokens.size(); ++i )
    {
        QString t = tokens.at(i);
        if( optsEnded ) { ctx.pos.append( t ); continue; }
        if( t == "--" ) { optsEnded = true; continue; }  // Everything after "--" is positional
        if( t.startsWith("--") && t.size() > 2 )
        {
            QString key = t.mid( 2 );
            int eq = key.indexOf('=');
            if( eq > 0 ) ctx.opts[key.left( eq )] = key.mid( eq+1 );
            else if( boolFlags.contains( key ) ) ctx.opts[key] = true;
            else if( i+1 < tokens.size() && !tokens.at(i+1).startsWith("--") )
                ctx.opts[key] = tokens.at( ++i );
            else ctx.opts[key] = true;
        }
        // a setting's name never has a '.': U1.IA=B is the 74HC85's pin IA=B (create-circuit #548)
        else if( t.contains('=') && !t.startsWith('=') && !t.startsWith('-') && !t.startsWith('>') && !t.startsWith('<')
              && !t.left( t.indexOf('=') ).contains('.') )
        {
            int eq = t.indexOf('=');
            ctx.sets[t.left( eq )] = t.mid( eq+1 );
        }
        else ctx.pos.append( t );
    }
    return true;
}

void CliApi::exec( const QJsonObject& req, std::function<void(QJsonObject)> done )
{
    QJsonValue id = req.value("id");
    m_cwd = req.value("cwd").toString();
    CliCtx ctx;
    QString cmd;
    QString error;

    if( req.contains("argv") )
    {
        if( !parseArgv( req.value("argv").toArray(), cmd, ctx, error ) )
        {
            done( QJsonObject{ {"id",id}, {"ok",false}, {"error",error} } );
            return;
        }
    }else{
        cmd = req.value("cmd").toString();
        QJsonObject args = req.value("args").toObject();
        for( QString key : args.keys() )
        {
            QJsonValue v = args.value( key );
            if( key == "_" ){
                for( QJsonValue p : v.toArray() ) ctx.pos.append( p.toVariant().toString() );
            }
            else if( key == "set" ) ctx.sets = v.toObject();
            else                    ctx.opts[key] = v;
    }   }

    auto makeReply = [id]( bool ok, QJsonValue result, QString err, QStringList msgs )
    {
        QJsonObject reply{ {"id",id}, {"ok",ok} };
        if( ok ) reply["result"] = result;
        else     reply["error"]  = err;
        if( !msgs.isEmpty() ) reply["messages"] = QJsonArray::fromStringList( msgs );
        return reply;
    };

    if( !m_cmds.contains( cmd ) )
    {
        QStringList verbs;
        for( QString name : m_cmds.keys() )
            if( name.startsWith( cmd+" ") ) verbs.append( name.mid( cmd.size()+1 ) );
        QString err = "unknown command: "+cmd;
        if( !ctx.pos.isEmpty() ) err += " "+ctx.pos.first();
        err += verbs.isEmpty() ? " (try: help)" : " (valid: "+cmd+" "+verbs.join("|")+")";
        done( makeReply( false, QJsonValue(), err, {} ) );
        return;
    }
    // --help on any command: its usage, never a run of it (scope data --help printed a channel's
    // samples, create-circuit #873)
    if( ctx.opts.contains("help") )
    {
        const CliCommand& h = m_cmds[cmd];
        done( makeReply( true, QJsonObject{ {"command",h.name}, {"usage",h.usage}, {"help",h.help} }, "", {} ) );
        return;
    }
    // name=value words reach only the commands that read them; anywhere else they were dropped
    // without a word (scope set SC InputImped=1G, create-circuit #266)
    static const QStringList takesSets = {"comp add","comp set","settings set","editor compiler","serial send","parts set"};
    if( !ctx.sets.isEmpty() && !takesSets.contains( cmd ) )
    {
        QStringList given;
        for( QString k : ctx.sets.keys() ) given.append( k+"="+ctx.sets.value( k ).toString() );
        QString err = cmd+" takes no name=value settings (got "+given.join(" ")+")";
        if( !ctx.pos.isEmpty() ) err += ": set a part's properties with comp set "+ctx.pos.first()+" "+given.join(" ");
        done( makeReply( false, QJsonValue(), err, {} ) );
        return;
    }
    // Read and change the circuit only between two solved steps, never while the worker is in the
    // middle of one (values of an unfinished iteration, or a race with the worker thread)
    if( Simulator::self() ) Simulator::self()->holdWorker();

    m_messages.clear();
    m_capturing = true;

    bool ok = true;
    QJsonValue result;
    try {
        result = m_cmds[cmd].fn( ctx );
    }
    catch( CliError& e ) { ok = false; error = e.msg; }
    catch( std::exception& e ) { ok = false; error = QString("internal error: ")+e.what(); }

    m_capturing = false;
    // A change while it runs or is paused (a property, a button, a byte sent): a keyframe now, so
    // going back to a time after it replays from a state that has it (specs/sim-control.md §4.8)
    static const QSet<QString> changes{ "comp set", "mcu eeprom", "mcu reset", "serial send", "settings set",
        "ui click", "ui dial", "ui drag", "ui press", "ui release", "ui set", "ui key", "ui type", "ui mouse", "script run" };
    if( ok && Simulator::self() && Simulator::self()->isRunning() && changes.contains( cmd )
        && SimHistory::self()->usable() ) SimHistory::self()->capture( Simulator::self(), true );
    if( Simulator::self() ) Simulator::self()->resumeWorker();
    QStringList msgs = m_messages;
    m_messages.clear();

    CliPendingPtr pending = ctx.pending();
    if( ok && pending )   // Reply will be sent later
    {
        pending->m_send = [done, makeReply, msgs]( bool ok, QJsonValue res, QString err )
        {
            done( makeReply( ok, res, err, msgs ) );
        };
        return;
    }
    done( makeReply( ok, result, error, msgs ) );
}

//----------------------------------------------------------------------------
// Core commands

void CliApi::registerCore()
{
    add("ping", "ping", "Check that SimulIDE is listening.", []( CliCtx& ) -> QJsonValue
    {
        return "pong";
    });

    add("version", "version", "SimulIDE version.", [this]( CliCtx& ) -> QJsonValue
    {
        return QJsonObject{
            {"version", QCoreApplication::applicationVersion() },
            {"headless", m_headless } };
    });

    add("help", "help [command]", "List commands, or show usage of one command.", [this]( CliCtx& c ) -> QJsonValue
    {
        QString filter = c.pos.join(" ");
        QJsonArray list;
        for( CliCommand& cmd : m_cmds )
        {
            if( !filter.isEmpty() && cmd.name != filter && !cmd.name.startsWith( filter+" ") ) continue;
            list.append( QJsonObject{ {"command",cmd.name}, {"usage",cmd.usage}, {"help",cmd.help} } );
        }
        if( list.isEmpty() ) throw CliError("unknown command: "+filter );
        return list;
    });
}
