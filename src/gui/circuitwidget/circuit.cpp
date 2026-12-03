/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QMessageBox>
#include <QFileDialog>
#include <QClipboard>
#include <QMimeData>
#include <QSet>
#include <QRegularExpression>
#include <QSettings>
#include <QtMath>
#include <QUrl>

#include "keyboardcontroller.h"
#include "circuit.h"
#include "inspector.h"
#include "appfonts.h"
#include "instrumentview.h"
#include "theme.h"
#include "simulator.h"
#include "itemlibrary.h"
#include "mainwindow.h"
#include "circuitwidget.h"
#include "comproperty.h"
#include "connectorline.h"
#include "componentselector.h"
#include "node.h"
#include "utils.h"
#include "subcircuit.h"
#include "subpackage.h"
#include "mcu.h"
#include "simulator.h"
#include "e-node.h"
#include "shield.h"
#include "linker.h"
#include "tunnel.h"
#include "triggers.h"
#include "scenarios.h"

Circuit* Circuit::m_pSelf = NULL;
int Circuit::s_docDepth = 0;

Circuit::Circuit( qreal x, qreal y, qreal width, qreal height, CircuitView*  parent )
       : QGraphicsScene( x, y, width, height, parent )
{
    m_simulator = new Simulator();
    m_triggers  = new Triggers();
    m_scenarios = new Scenarios();
    m_simulator->setSimWatch( m_triggers );
    Tunnel::clearTunnels();

    setObjectName( "Circuit" );
    setParent( parent );
    m_graphicView = parent;
    m_scenerect.setRect( x, y, width, height );
    setSceneRect( QRectF(x, y, width, height) );

    m_pSelf = this;

    m_busy       = false;
    m_undo       = false;
    m_redo       = false;
    m_changed    = false;
    m_animate    = false;
    m_chargeScale = 0;
    m_currentScale = 0;
    m_pasting    = false;
    m_deleting   = false;
    m_loading    = false;
    m_conStarted = false;
    m_acceptKeys = true;
    m_cicuitBatch = 0;
    m_editCount = 0;

    m_board = NULL;
    m_newConnector = NULL;
    m_subCircuit = NULL;
    m_seqNumber = 0;
    m_conNumber = 0;
    m_maxUndoSteps = 100;
    m_undoIndex = -1;

    // Headless (CLI) instances keep no backup: it would clash with the GUI's
    if( !MainWindow::self()->headless() ) m_backupPath = MainWindow::self()->getConfigPath("backup.sim1");
    m_hideGrid   = MainWindow::self()->settings()->value( "Circuit/hideGrid" ).toBool();
    m_filePath   = "";//qApp->applicationDirPath()+"/new.simu"; // AppImage tries to write in read olny filesystem

    connect( &m_bckpTimer, &QTimer::timeout,
                     this,&Circuit::saveBackup, Qt::UniqueConnection );
    connect( this, &QGraphicsScene::selectionChanged, this, [this](){ filterLockedSelection(); } );
    m_flashTimer.setInterval( 16 );
    connect( &m_flashTimer, &QTimer::timeout, this, [this](){
        if( m_flashClock.elapsed() > 450 ){ m_flashTimer.stop(); m_flashUids.clear(); }
        update( m_flashArea );
    });

    qDebug() << endl << "-------------------------------------------------";
    qDebug() << "                   NEW CIRCUIT                   "<<endl;
}

Circuit::~Circuit()
{
    m_deleting = true;                    // The scene's own destructor removes the items: no
    disconnect( this, &QGraphicsScene::selectionChanged, nullptr, nullptr );   // selection hooks then
    m_flashTimer.stop();
    delete m_simulator;   // Waits for the worker: the triggers' checks are no longer used
    delete m_triggers;
    delete m_scenarios;

    m_bckpTimer.stop();
    m_undoStack.clear();

    if( m_backupPath.isEmpty() ) return;
    QFile file( m_backupPath );
    if( !file.exists() ) return;
    QFile::remove( m_backupPath ); // Remove backup file
}

Component* Circuit::getCompById( QString id )
{
    for( Component* comp : m_compList ) if( comp->getUid() == id ) return comp;
    return NULL;
}

QString Circuit::getSeqNumber( QString name )
{
    QStringList words = name.split("-");
    for( int i=1; i<words.size(); ++i )    // Start at second word, first must be name
    {
        QString word = words.at( i );
        bool ok;
        word.toInt( &ok );  // If it converts to int, then this is old seqNumber
        if( ok ) return word;
    }
    return "";
}

QString Circuit::replaceId( QString pinName )
{
    QStringList words = pinName.split("-");
    for( int i=1; i<words.size(); ++i )    // Start at second word, first must be name
    {
        QString word = words.at( i );
        bool ok;
        word.toInt( &ok );  // If it converts to int, then this is old seqNumber
        if( ok ){
            words.replace( i, m_idMap.value( word ) );
            break;
        }
    }
    return words.join("-");
}

Pin* Circuit::findPin( int x, int y, QString id )
{
    // qDebug() << "Circuit::findPin" << id;
    QRectF itemRect = QRectF ( x-4, y-4, 8, 8 );

    QList<QGraphicsItem*> list = items( itemRect ); // List of items in (x, y)
    for( QGraphicsItem* it : list )
    {
        Pin* pin =  qgraphicsitem_cast<Pin*>( it );
        if( pin && pin->pinId().left(1) == id.left(1) && !pin->connector() ) return pin; // Check if names start by same letter
    }
    for( QGraphicsItem* it : list ) // Not found by first letter, take first Pin
    {
        Pin* pin =  qgraphicsitem_cast<Pin*>( it );
        if( pin ) return pin;
    }
    return NULL;
}

void Circuit::loadCircuit( QString fileName )
{
    if( m_conStarted ) return;

    m_busy = true;
    m_loading = true;
    m_filePath = fileName;
    m_error = 0;

    QString doc = fileToString( fileName, "Circuit::loadCircuit" );
    m_description = descriptionFromDoc( doc );
    loadStrDoc( doc );
    m_triggers->fromDoc( doc );
    m_scenarios->fromDoc( doc );

    m_busy = false;
    m_loading = false;

    if( m_error != 0 ) clearCircuit();
    else{
        if( !InstrumentView::self()->shown() ) InstrumentView::self()->apply();
        m_graphicView->zoomToFit();
        CircuitWidget::self()->printDescription();
        qDebug() << "Circuit Loaded: ";
        qDebug() << fileName;
}   }

void Circuit::loadStrDoc( QString &doc )
{
    DocBuild fromDoc;
    QApplication::setOverrideCursor(Qt::WaitCursor);

    QList<Linker*> linkList;   // Linked  Component list
    QList<Component*> compList;   // Pasting Component list
    QList<Connector*> conList;    // Pasting Connector list
    QList<Node*> nodeList;        // Pasting node list

    m_newComp = NULL;
    QList<ShieldSubc*> shieldList;

    int rev = 0;
    m_busy  = true;
    if( !m_undo && !m_redo ) m_LdPinMap.clear();

    QVector<QStringRef> docLines = doc.splitRef("\n");
    for( QStringRef line : docLines )
    {
        if( line.startsWith( "<circuit") && !m_pasting )
        {
            line = line.mid( 9, line.length()-11 );
            QVector<QStringRef> props = line.split(" ");
            for( QStringRef prop : props )
            {
                QVector<QStringRef> p = prop.split("=");
                if( p.size() != 2 ) continue;

                QStringRef name = p.first(), val = p.last();
                val = val.mid( 1, val.lastIndexOf("\"")-1 ); // Remove "

                if     ( name == "stepSize") m_simulator->setStepSize( val.toULongLong() );
                else if( name == "stepsPS" ) m_simulator->setStepsPerSec( val.toULongLong() );
                else if( name == "NLsteps" ) m_simulator->setMaxNlSteps( val.toUInt() );
                else if( name == "reaStep" ) m_simulator->setreactStep( val.toULongLong() );
                else if( name == "supplyRamp" ) m_simulator->setSupplyRamp( val.toULongLong() );
                else if( name == "skip"    ) m_simulator->setSkipInterval( val.toULongLong() ); // 0 = 1 step
                else if( name == "speedLock" ) m_simulator->setSpeedLock( val.toInt() );
                else if( name == "lockMaxStep" ) m_simulator->setLockMaxStep( val.toULongLong() ); // 0 = 100 × reaStep
                else if( name == "animate" ) setAnimate( val.toInt() );
                else if( name == "chargeScale" ) m_chargeScale = val.toDouble();
                else if( name == "currentScale" ) m_currentScale = val.toDouble();
                else if( name == "rev"     ) rev = val.toInt();
                else if( name.startsWith("noise") )                 // Transient noise (docs/NOISE_SPEC.md)
                {
                    NoiseSettings& n = m_simulator->noise();
                    if     ( name == "noise"      ) n.on    = val.toInt() != 0;
                    else if( name == "noiseBW"    ){ double d = val.toDouble(); if( d > 0 && d <= 5e11 ) n.bw = d; }   // Same limits as the CLI (inf, nan: kept at default)
                    else if( name == "noiseScale" ){ double d = val.toDouble(); if( d >= 0 && d <= 1e12 ) n.scale = d; }
                    else if( name == "noiseSeed"  ) n.seed  = val.toULongLong();
                    else if( name == "noiseStart" ) n.start = val.toULongLong();
                    else if( name == "noiseStop"  ) n.stop  = val.toULongLong();
                    else if( name == "noiseOff"   ){
                        n.off.clear();
                        for( QString e : QUrl::fromPercentEncoding( val.toString().toUtf8() ).split(",", QString::SkipEmptyParts ) )
                            n.off.append( e.trimmed() );
                    }
                    if( CircuitWidget::self() ) CircuitWidget::self()->updateNoise();
                }
            }
        }
        else if( line.contains("<mainCompProps") )
        {
            if( !m_subCircuit ) continue;
            Component* mComp = m_subCircuit->getMainComp();      // Old circuits with only 1 MainComp
            if( !mComp ) continue;

            QString propName = "";
            QVector<QStringRef> props = line.split("\"");
            for( QStringRef prop : props )
            {
                if( prop.endsWith("=") )
                {
                    prop = prop.split(" ").last();
                    propName = prop.toString().mid( 0, prop.length()-1 );
                    continue;
                }
                else if( prop.endsWith("/>") ) continue;
                if( propName == "MainCompId")  // If more than 1 mainComp then get Component
                {
                    QString compName = prop.toString();
                    mComp = m_subCircuit->getMainComp( compName );
                    if( !mComp ) qDebug() << "ERROR: Could not get Main Component:"<< compName;
                }
                else if( mComp ) mComp->setPropStr( propName, prop.toString() );

                propName = "";
            }
        }
        else if( line.startsWith("<item") )
        {
            QString uid, newUid, type, label, newNum;

            QStringRef name;
            QVector<QStringRef> props = line.split("\"");
            QHash<QStringRef, QStringRef> properties;
            for( QStringRef prop : props )
            {
                if( prop.size() > 1 && prop.endsWith("=") )
                {
                    prop = prop.split(" ").last();
                    name = prop.mid( 0, prop.length()-1 );
                    continue;
                }
                else if( prop.endsWith(">") ) continue;
                else{
                    if     ( name == "itemtype"   ) type  = prop.toString();
                    else if( name == "uid"        ) uid   = prop.toString();
                    else if( name == "CircId"     ) uid   = prop.toString();
                    else if( name == "objectName" ) uid   = prop.toString();
                    else if( name == "label"      ) label = prop.toString();
                    else if( name == "id"         ) label = prop.toString();
                    else properties[name] = prop ;
            }   }
            if( type.isEmpty() ) { qDebug() << "ERROR: Component with no type:"<<label<< uid; continue;}

            if( m_pasting ) // Create new id
            {
                if( type == "Connector" ) newUid = "Connector-"+newConnectorId();
                else{
                    newNum = newSceneId();
                    if( type == "Subcircuit" || type == "MCU" )
                        newUid = uid.split("-").first()+"-"+newNum;
                    else newUid = type+"-"+newNum;
                }
            }
            else newUid = uid;
            if( m_pasting && type != "Connector" ) m_pasteUids[uid] = newUid;   // Their triggers follow (§9)

            if( type == "Connector" )
            {
                Pin* startpin = NULL;
                Pin* endpin   = NULL;
                QString startpinid, endpinid;
                QStringList pointList;
                QList<QPair<QString,QString>> conStyle;

                QString name;
                QStringRef val;
                for( QStringRef prop : properties.keys() )
                {
                    name = prop.toString();
                    val  = properties.value( prop );

                    if     ( name == "startpinid") startpinid = val.toString();
                    else if( name == "endpinid"  ) endpinid   = val.toString();
                    else if( name == "pointList" ) pointList  = val.toString().split(",");
                    else if( name == "color" || name == "bandColor" || name == "bandWidth" )
                        conStyle.append( qMakePair( name, val.toString() ) );   // specs/wire-colors.md
                    //else if( name == "uid"       ) uid        = val.toString();
                }
                if( m_pasting )
                {
                    startpinid = replaceId( startpinid );
                    endpinid   = replaceId( endpinid );
                }
                if( m_undo || m_redo )
                {
                    startpin = m_pinMap.value( startpinid );
                    endpin   = m_pinMap.value( endpinid );
                }else{
                    startpin = m_LdPinMap.value( startpinid );
                    endpin   = m_LdPinMap.value( endpinid );
                }

                if( !startpin ) // Pin not found by name... find it by pos
                {
                    int itemX = pointList.first().toInt();
                    int itemY = pointList.at(1).toInt();
                    startpin = findPin( itemX, itemY, startpinid );
                }
                if( !endpin ) // Pin not found by name... find it by pos
                {
                    int itemX = pointList.at( pointList.size()-2 ).toInt();
                    int itemY = pointList.last().toInt();
                    endpin = findPin( itemX, itemY, endpinid );
                }
                if( startpin && startpin->connector() ) startpin = NULL;
                if( endpin   && endpin->connector()   ) endpin   = NULL;

                if( startpin && endpin )    // Create Connector
                {
                    if( newUid.isEmpty() ) newUid = "connector-"+newConnectorId();
                    Connector* con = new Connector( type, newUid, startpin, endpin );
                    con->setPointList( pointList );
                    for( auto& st : conStyle ) con->setPropStr( st.first, st.second );
                    conList.append( con );
                    m_newComp = con;
                    if( !rev ){
                        startpin->isMoved();
                        endpin->isMoved();
                    }
                    int number = newUid.split("-").last().toInt();
                    if( number > m_conNumber ) m_conNumber = number; // Adjust Connector counter: m_conNumber
                }
                else if( !m_pasting /*&& !m_undo && !m_redo*/ )// Start or End pin not found
                {
                    if( !startpin ) qDebug() << "\n   ERROR!!  Circuit::loadStrDoc:  null startpin in Connector" << uid << startpinid;
                    if( !endpin   ) qDebug() << "\n   ERROR!!  Circuit::loadStrDoc:  null endpin in Connector"   << uid << endpinid;
            }   }
            else if( type == "Node")
            {
                Node* joint = new Node( type, newUid );
                if( m_pasting )
                {
                    m_idMap[getSeqNumber( uid )] = newNum; // Map simu id to new id
                    joint->setSelected( true );
                }
                QString name;
                QStringRef val;
                for( QStringRef prop : properties.keys() )
                {
                    name = prop.toString();
                    val  = properties.value( prop );
                    if     ( name == "Pos") joint->setPropStr( "Pos", val.toString() );
                    else if( name == "x"  ) joint->setX( val.toInt() );
                    else if( name == "y"  ) joint->setY( val.toInt() );
                }
                int number = joint->getUid().split("-").last().toInt();
                if( number > m_seqNumber ) m_seqNumber = number; // Adjust item counter: m_seqNumber
                addItem( joint );
                nodeList.append( joint );
                m_newComp = joint;
                m_compMap[newUid] = joint;
            }
            else{
                bool oldArduino = false;
                if( type == "Arduino" ){
                    oldArduino = true;
                    type = "Subcircuit";
                    newUid = newUid.remove( "Arduino " );
                }
                else if( type == "AVR" ){
                    type = "MCU";
                    newUid = newUid.replace( "at", "" );
                }
                else if( type == "PIC" ){
                    type = "MCU";
                    newUid = newUid.replace( "pic", "p" );
                }
                else if( type == "Frequencimeter" ) type = "FreqMeter";
                m_subCircuit= nullptr;  // Subcircuits set this value
                Component* comp = createItem( type, newUid );
                if( comp )
                {
                    m_newComp = comp;
                    if( m_pasting ) m_idMap[getSeqNumber( uid )] = newNum; // Map simu id to new id

                    Mcu* mcu = NULL;
                    if( oldArduino )
                    {
                        SubCircuit* subci = static_cast<SubCircuit*>(comp);
                        mcu = static_cast<Mcu*>( subci->getMainComp() );
                    }
                    if( comp->itemType() == "Subcircuit")
                    {
                        QString subcType = m_subCircuit->subcTypeStr();
                        if( subcType == "Shield" || subcType == "Module" )
                        {
                            ShieldSubc* shield = static_cast<ShieldSubc*>(comp);
                            shieldList.append( shield );
                        }
                    }
                    comp->setPropStr( "label", label ); //setIdLabel( label );

                    QList<propGroup>* groups = comp->properties(); // Set properties in correct order
                    for( propGroup group : *groups )
                    {
                        QList<ComProperty*> propList = group.propList;
                        if( propList.isEmpty() ) continue;
                        for( ComProperty* prop : propList )
                        {
                            QString qpn = prop->name();
                            QStringRef pn( &qpn );
                            if( !properties.contains( pn ) ) continue;
                            prop->setValStr( properties.value( pn ).toString() );
                            properties.remove( pn );
                        }
                    }
                    QString propName;
                    QString value;
                    for( QStringRef prop : properties.keys() ) // Properties not recognized (old versions)
                    {
                        propName = prop.toString();
                        value    = properties.value( prop ).toString();
                        if( !comp->setPropStr( propName, value ) ) // SUBSTITUTIONS
                        {
                            if( propName == "Propagation_Delay_ns") { propName = "Tpd_ps"; value.append("000"); }
                            else                                    Component::substitution( propName );

                            if( !comp->setPropStr( propName, value ) )
                                if( oldArduino && mcu ) mcu->setPropStr( propName, value );
                        }
                    }
                    int number = comp->getUid().split("-").last().toInt();
                    if( number > m_seqNumber ) m_seqNumber = number;               // Adjust item counter: m_seqNumber
                    addItem( comp );
                    if( m_pasting ) comp->setIdLabel( newUid );
                    comp->updtLabelPos();
                    comp->updtValLabelPos();
                    if( type == "Package" ) compList.prepend( comp );
                    else                    compList.append( comp );
                    if( comp->m_isLinker ){
                        Linker* l = dynamic_cast<Linker*>(comp);
                        if( l->hasLinks() ) linkList.append( l );
                    }
                }
                else qDebug() << " ERROR Creating Component: "<< type << uid;
    }   }   }
    if( m_pasting )
    {
        for( Component* comp : compList ) { comp->setSelected( true ); comp->move( m_deltaMove ); }
        for( Component* comp : nodeList ) { comp->setSelected( true ); comp->move( m_deltaMove ); }
        for( Connector* con  : conList )  { con->setSelected( true );  con->move( m_deltaMove ); }
    }
    else for( Component* comp : compList ) { comp->moveSignal(); }

    for( Linker* l : linkList ) l->createLinks( &compList );

    m_compList += compList;
    m_nodeList += nodeList;
    m_connList += conList;

    // Take care about unconnected Joints
    if( !m_undo && !m_redo )  for( Node* joint : nodeList ) joint->checkRemove(); // Only removed if some missing connector
    for( ShieldSubc* shield : shieldList ) shield->connectBoard();

    setAnimate( m_animate ); // Force Pin update

    if( m_pasting ) m_idMap.clear();
    m_busy = false;
    m_subCircuit = NULL;
    QApplication::restoreOverrideCursor();
    update();
}

QString Circuit::circuitHeader()
{
    QString header = "<circuit version=\""+QString( APP_VERSION )+"\" rev=\""+QString( REVNO )+"\" ";
    header += "stepSize=\""+QString::number( m_simulator->stepSize() )+"\" ";
    header += "stepsPS=\""+QString::number( m_simulator->stepsPerSec() )+"\" ";
    header += "NLsteps=\""+QString::number( m_simulator->maxNlSteps() )+"\" ";
    header += "reaStep=\""+QString::number( m_simulator->reactStep() )+"\" ";
    if( m_simulator->supplyRamp() ) header += "supplyRamp=\""+QString::number( m_simulator->supplyRamp() )+"\" ";
    if( m_simulator->skipInterval() != 1000000000 ) header += "skip=\""+QString::number( m_simulator->skipInterval() )+"\" ";  // Default 1 ms
    if( m_simulator->speedLock() ) header += "speedLock=\"1\" ";
    if( m_simulator->lockMaxStepSet() ) header += "lockMaxStep=\""+QString::number( m_simulator->lockMaxStepSet() )+"\" ";
    header += "animate=\""+QString::number( m_animate )+"\" ";
    if( m_chargeScale > 0 ) header += "chargeScale=\""+QString::number( m_chargeScale )+"\" ";
    if( m_currentScale > 0 ) header += "currentScale=\""+QString::number( m_currentScale )+"\" ";
    const NoiseSettings& n = m_simulator->noise();   // Only when used: files without noise stay as they were
    if( !n.isDefault() )
    {
        header += "noise=\""+QString::number( n.on ? 1 : 0 )+"\" ";
        header += "noiseBW=\""+QString::number( n.bw, 'g', 15 )+"\" ";
        header += "noiseScale=\""+QString::number( n.scale, 'g', 15 )+"\" ";
        header += "noiseSeed=\""+QString::number( n.seed )+"\" ";
        header += "noiseStart=\""+QString::number( n.start )+"\" ";
        header += "noiseStop=\""+QString::number( n.stop )+"\" ";
        if( !n.off.isEmpty() )
            header += "noiseOff=\""+QString::fromUtf8( QUrl::toPercentEncoding( n.off.join(","), ",:-_.@" ) )+"\" ";
    }
    header += ">\n";
    return header;
}
// <description> sits between the header and the items, its text XML-escaped, so no line of it
// looks like an item to the line-based loader (and older versions skip it)
QString Circuit::descriptionToXml()
{
    QString d = m_description.trimmed();
    if( d.isEmpty() ) return "";
    d.replace("&","&amp;").replace("<","&lt;").replace(">","&gt;");
    return "<description>\n"+d+"\n</description>\n\n";
}

QString Circuit::descriptionFromDoc( const QString &doc )
{
    int start = doc.indexOf("<description>");
    if( start < 0 ) return "";
    int end = doc.indexOf("</description>", start );
    if( end < 0 ) return "";
    start += 13;
    QString d = doc.mid( start, end-start ).trimmed();
    d.replace("&lt;","<").replace("&gt;",">").replace("&quot;","\"").replace("&apos;","'").replace("&amp;","&");
    return d;
}

void Circuit::setDescription( QString d )
{
    d = d.trimmed();
    if( d == m_description ) return;
    m_description = d;
    setChanged();
}

QString Circuit::circuitToString()
{
    if( m_board && m_board->m_boardMode ) m_board->setBoardMode( false );

    QString circuit = circuitHeader();
    circuit += descriptionToXml();
    for( Component* comp : m_compList ) circuit += comp->toString();
    for( Node* node      : m_nodeList ) circuit += node->toString();
    for( Connector* conn : m_connList ) circuit += conn->toString();
    circuit += m_triggers->toXml();
    circuit += m_scenarios->toXml();
    circuit += "\n</circuit>";

    if( m_board && m_board->m_boardMode ) m_board->setBoardMode( true );
    return circuit;
}

bool Circuit::saveString( QString &fileName, QString doc )
{
    QFile file( fileName );
    if( !file.open( QFile::WriteOnly | QFile::Text ))
    {
        QApplication::restoreOverrideCursor();
        QMessageBox::warning( NULL, "Circuit::saveString",
        tr("Cannot write file %1:\n%2.").arg(fileName).arg(file.errorString()));
        return false;
    }
    QTextStream out(&file);
    out.setCodec("UTF-8");
    out << doc;
    file.close();

    return true;
}

bool Circuit::saveCircuit( QString filePath )
{
    if( m_conStarted ) return false;

    QApplication::setOverrideCursor(Qt::WaitCursor);

    QString oldFilePath = m_filePath;
    m_filePath = filePath;

    bool saved = saveString( filePath, circuitToString() );
    if( saved )
    {
        qDebug() << "\nCircuit Saved: \n" << filePath;
        QFile file( m_backupPath );
        if( !m_backupPath.isEmpty() && file.exists() ) QFile::remove( m_backupPath ); // Remove backup file
    }
    else m_filePath = oldFilePath;

    QApplication::restoreOverrideCursor();
    return saved;
}

void Circuit::importCircuit()
{
    if( m_conStarted ) return;

    m_deltaMove = QPointF( 0, 0 );

    QString filePath = QFileDialog::getOpenFileName( 0l, tr("Import Circuit"), m_filePath,
                                          tr("Circuits (*.sim*);;All files (*.*)"));

    if( !filePath.isEmpty()
     && ( filePath.endsWith(".simu") || filePath.endsWith(".sim1") ) )
    {
        QString doc = fileToString( filePath, "Circuit::importCirc" );
        QApplication::clipboard()->setText( doc );

        m_eventpoint = QPointF(0,0);
        paste( QPointF(0,0) );
    }
}

Component* Circuit::createItem( QString type, QString id, bool map )
{
    Component* comp = NULL;
    for( LibraryItem* item : ItemLibrary::self()->items() )
    {
        if( !item->createItemFnPtr() ) continue; // Is category
        if( item->type() != type ) continue;

        comp = item->createItemFnPtr()( type, id );
        break;
    }
    if( comp && Inspector::supports( comp ) ) comp->addInspectProps();   // specs/live-inspect.md
    if( comp ) comp->addBomProps();   // After the part's own groups (specs/parts-pane.md §3.1)
    if( map ) m_compMap[id] = comp;
    return comp;
}

void Circuit::removeItems()                     // Remove Selected items
{
    if( m_conStarted ) return;
    dropLockedSelection( tr("deleted") );        // specs/parts-pane.md §10.2
    if( selectedItems().isEmpty() ) return;
    m_busy = true;
    if( m_simulator->isRunning() ) CircuitWidget::self()->powerCircOff();

    beginUndoStep(); // Save current state

    QList<Component*> comps;
    for( QGraphicsItem* item : selectedItems() )    // Find all Components to be removed
    {
        if( item->type() == QGraphicsItem::UserType+1 ) // Component: add Component to list
        {
            Component* comp = qgraphicsitem_cast<Component*>( item );
            if( m_oldComps.contains( comp ) ) comps.append( comp );
    }   }

    // Remove selected Connectors one at a time, scanning the selection again after
    // each one: removing a wire can dissolve a junction Node, which merges its two
    // remaining wires into a new Connector (selected if either was selected).
    QList<Connector*> done;
    auto removeSelectedConns = [&](){
        while( true )
        {
            Connector* next = nullptr;
            for( QGraphicsItem* item : selectedItems() )
            {
                if( item->type() != QGraphicsItem::UserType+2 ) continue; // ConnectorLine
                Connector* con = qgraphicsitem_cast<ConnectorLine*>( item )->connector();
                if( m_connList.contains( con ) && !done.contains( con ) ) { next = con; break; }
            }
            if( !next ) break;
            done.append( next );
            removeConnector( next );                                // Remove Connector (does not delete)
    }   };
    removeSelectedConns();
    for( Component* comp: comps ){
        if( comp->itemType() == "Node" ) removeNode( (Node*)comp ); // Remove Nodes (does not delete)
        else                             removeComp( comp );        // Remove Components (does not delete)
    }
    removeSelectedConns();                                          // Wires merged while removing components
    endUndoStep();                                           // Calculates items actually created/removed

    for( QGraphicsItem* item : selectedItems() ) item->setSelected( false );
    m_busy = false;
}

void Circuit::removeComp( Component* comp )
{
    //if( comp->parentItem() ) return; // subcircuit
    if( !m_undo && !m_redo && !m_loading && !m_deleting && m_compList.contains( comp ) )   // Its triggers (D18):
    {                                                                   // in the same undo step
        QString undo = m_triggers->partRemoving( comp );
        if( !undo.isEmpty() ) addCompChange( "__triggers__", "triggers", undo );
    }
    m_compRemoved = false;
    comp->remove();
    if( !m_compRemoved ) return;

    if( m_compList.contains( comp ) ) m_compList.removeOne( comp );
    m_selOrder.removeAll( comp );
    m_lockSelOk.remove( comp );
    removeItem( comp );
    m_compMap.remove( comp->getUid() );
    if( !m_removedComps.contains( comp ) ) m_removedComps.append( comp );
}

void Circuit::removeNode( Node* node )
{
    if( !m_nodeList.contains(node) ) return;
    if( m_deleting ) return;
    m_nodeList.removeOne( node );
    m_compMap.remove( node->getUid() );
    removeItem( node );
    if( !m_removedComps.contains( node ) ) m_removedComps.append( node );
}

void Circuit::removeConnector( Connector* conn )
{
    if( !m_connList.contains(conn) ) return;
    conn->remove();
    m_connList.removeOne( conn );
    m_compMap.remove( conn->getUid() );
    if( !m_removedComps.contains( conn ) ) m_removedComps.append( conn );
}

void Circuit::clearCircuit() // Remove everything ( Clear Circuit )
{
    if( m_conStarted ) return;
    m_deleting = true;
    if( m_simulator->isRunning() ) CircuitWidget::self()->powerCircOff();

    for( Component* comp : m_compList )
    {
        //if( comp->parentItem() ) continue; // Shields are deleted with parent if attached
        comp->remove();
        if( comp->scene() ) removeItem( comp );
        delete comp;
    }
    for( Node* node : m_nodeList )
    {
        if( node->scene() ) removeItem( node );
        delete node;
    }
    m_deleting = false;
}

void Circuit::saveBackup()
{
    if( m_simulator->isRunning() || m_backupPath.isEmpty() ) return;
    if( !m_changed || m_conStarted || m_busy || m_deleting ) return;
    m_changed = false;

    m_busy = true;
    saveString( m_backupPath, circuitToString() ); // Backup file
    m_busy = false;
}

void Circuit::setChanged()
{
    m_changed = true;
    QString title = MainWindow::self()->windowTitle();
    if( !title.endsWith('*') ) MainWindow::self()->setWindowTitle(title+'*');
}

void Circuit::saveChanges()
{
    if( m_conStarted || m_circChange.size() == 0 ) return;
    setChanged();
    if( !InstrumentView::self()->shown() ) InstrumentView::self()->apply(); // New parts and wires too

    while( m_undoStack.size() > (m_undoIndex+1) ) m_undoStack.removeLast();

    m_undoStack.append( m_circChange );
    if( m_undoStack.size() > m_maxUndoSteps )
    {
        m_undoStack.takeFirst();
        m_undoIndex--;
    }
    m_undoIndex++;
    m_editCount++;

    clearCircChanges();
    m_cicuitBatch = 0;  // Ends all CicuitChanges
    deleteRemoved();    // Delete Removed Components;

    /// qDebug() << "Circuit::saveChanges ---------------------------"<<m_undoIndex<<m_undoStack.size()<<endl;
}

void Circuit::deleteRemoved()
{
    for( CompBase* comp : m_removedComps ) delete comp;
    m_removedComps.clear();
}

void Circuit::removeLastUndo()
{
    if( m_undoStack.isEmpty() ) return;
    m_undoStack.takeLast();
    m_undoIndex--;
}

void Circuit::beginCircuitBatch() // Don't create/remove
{
    /// qDebug() << "Circuit::beginCircuitBatch";
    if( !m_cicuitBatch ) clearCircChanges();
    m_cicuitBatch++;
}

void Circuit::endCircuitBatch() // Don't create/remove
{
    /// qDebug() << "Circuit::endCircuitBatch";
    if( m_cicuitBatch > 0 ){
        m_cicuitBatch--;
        if( m_cicuitBatch == 0 ) saveChanges();
    }
}

void Circuit::cancelUndoStep()
{
    calcCircuitChanges();
    if( m_circChange.size() )
    {
        endCircuitBatch();
        undo();
        m_undoStack.takeLast();
    }
    else m_cicuitBatch = 0;
    /// qDebug() << "Circuit::cancelUndoStep--------------------------------"<<endl;
}

void Circuit::beginUndoStep() // Save current state
{
    beginCircuitBatch();

    m_oldConns = m_connList;
    m_oldComps = m_compList;
    m_oldNodes = m_nodeList;
    m_compStrMap.clear();      /// FIXME: optimize this, we are saving the whole circuit every time

    //save all comps
    for( Connector* conn : m_oldConns ) m_compStrMap.insert( conn, conn->toString() );
    for( Node*      node : m_oldNodes ) m_compStrMap.insert( node, node->toString() );
    for( Component* comp : m_oldComps ) m_compStrMap.insert( comp, comp->toString() );
}

void Circuit::endUndoStep()   //
{
    calcCircuitChanges();
    endCircuitBatch();
}

void Circuit::calcCircuitChanges()   // Calculates created/removed
{
    /// qDebug() << "Circuit::calcCicuitChanges Removed:";
    // Items Removed
    QList<Connector*> removedConns = substract( m_oldConns, m_connList );
    QList<Node*>      removedNodes = substract( m_oldNodes, m_nodeList );
    QList<Component*> removedComps = substract( m_oldComps, m_compList );

    for( Connector* conn : removedConns ) addCompChange( conn->getUid(), COMP_STATE_NEW, m_compStrMap.value(conn) );
    for( Node*      node : removedNodes ) addCompChange( node->getUid(), COMP_STATE_NEW, m_compStrMap.value(node) );
    for( Component* comp : removedComps ) addCompChange( comp->getUid(), COMP_STATE_NEW, m_compStrMap.value(comp) );

    /// qDebug() << "Circuit::calcCicuitChanges Created:";
    // Items Created
    QList<Connector*> createdConns = substract( m_connList, m_oldConns );
    QList<Node*>      createdNodes = substract( m_nodeList, m_oldNodes );
    QList<Component*> createdComps = substract( m_compList, m_oldComps );

    for( Component* comp : createdComps ) addCompChange( comp->getUid(), COMP_STATE_NEW, "" );
    for( Node*      node : createdNodes ) addCompChange( node->getUid(), COMP_STATE_NEW, "" );
    for( Connector* conn : createdConns ) addCompChange( conn->getUid(), COMP_STATE_NEW, "" );
}

void Circuit::saveCompChange( QString component, QString property, QString undoVal )
{
    clearCircChanges();
    addCompChange( component, property, undoVal );
    saveChanges();
}

void Circuit::addCompChange( QString component, QString property, QString undoVal )
{
    if( m_loading || m_deleting ) return;                      /// qDebug() << "Circuit::addCompChange      " << component << property;// << value;
    compChange cChange{ component, property, undoVal, "" };
    m_circChange.compChanges.append( cChange );
}

void Circuit::restoreState()
{
    circChange& step = m_undoStack[ m_undoIndex ];

    if( m_simulator->isRunning() ) // Plain value changes are applied live, like in the dialog
    {
        bool structural = false;
        for( compChange& c : step.compChanges )
        {
            if( c.component == "__triggers__" ) continue;   // Applied at the next frame
            if( c.component == "__scenarios__" ) continue;  // The list only
            CompBase* comp = m_compMap.value( c.component );
            ComProperty* p = comp ? comp->property( c.property ) : nullptr;
            if( c.property == COMP_STATE_NEW || !p || (p->flags() & propNoCopy) ) { structural = true; break; }
        }
        if( structural ) CircuitWidget::self()->powerCircOff();
    }
    m_busy = true;

    int iStep, i;
    if( m_undo ) { iStep = -1; i = step.compChanges.size()-1; }
    else         { iStep =  1; i = 0; }

    while( i>=0 && i < step.compChanges.size() )
    {
        compChange* cChange = &step.compChanges[i];
        i += iStep;
        QString propName   = cChange->property;
        QString propVal    = m_undo ? cChange->undoValue : cChange->redoValue;
        CompBase* comp     = m_compMap.value( cChange->component );             /// qDebug() << "Circuit::restoreState"<< cChange->component << propName << comp;

        if( cChange->component == "__scenarios__" )  // The circuit's scenarios (Scenarios::edited)
        {
            if( m_undo && cChange->redoValue.isEmpty() ) cChange->redoValue = m_scenarios->toXml()+" ";
            m_scenarios->restoreXml( propVal );
            continue;
        }
        if( cChange->component == "__triggers__" )   // The circuit's triggers (Triggers::edited)
        {
            if( m_undo && cChange->redoValue.isEmpty() ) cChange->redoValue = m_triggers->toXml()+" ";
            m_triggers->restoreXml( propVal );
            continue;
        }

        if( propName == COMP_STATE_NEW )  // Create/Remove Item
        {
            if( propVal.isEmpty() )       // Remove item
            {
                if( !comp ) continue;
                if( m_undo && cChange->redoValue.isEmpty() ) cChange->redoValue = comp->toString();

                if     ( comp->itemType() == "Connector" ) removeConnector( (Connector*)comp );
                else if( comp->itemType() == "Node"      ) removeNode( (Node*)comp );
                else                                       removeComp( (Component*)comp );
            }
            else loadStrDoc( propVal );   // Create Item
        }
        else if( comp )                   // Modify Property
        {
            if( m_undo && cChange->redoValue.isEmpty() ) cChange->redoValue = comp->getPropStr( propName );
            comp->setPropStr( propName, propVal );
        }
    }
    m_busy = false;
    deleteRemoved();                      // Delete Removed Components;
    for( Connector* con : m_connList ) {
        if( m_board && m_board->m_boardMode ) con->setVisib( false );
        else{
            con->startPin()->isMoved();
            con->endPin()->isMoved();
        }
    }
    update();
}

// The undo steps saved after index become one step (several edits of one key, e.g.
// the keyboard's rotation plus its alignment shift). Undo replays it backwards, as
// it would the separate steps
void Circuit::joinUndoSteps( int index )
{
    while( m_undoIndex > index+1 && m_undoIndex < m_undoStack.size() )
    {
        m_undoStack[ m_undoIndex-1 ].compChanges += m_undoStack[ m_undoIndex ].compChanges;
        m_undoStack.removeAt( m_undoIndex );
        m_undoIndex--;
    }
}

void Circuit::undo()
{
    if( m_busy || m_deleting || m_conStarted || m_undoIndex < 0 ) return; /// qDebug() << "\nCircuit::undo"<<m_undoIndex<<m_undoStack.size();
    m_undo = true;
    m_editCount++;
    restoreState();
    m_undoIndex--;
    m_undo = false;
}

void Circuit::redo()
{
    if( m_busy || m_deleting || m_conStarted || m_undoIndex >= (m_undoStack.size()-1) ) return;
    m_redo = true;
    m_editCount++;
    m_undoIndex++;                                 /// qDebug() << "\nCircuit::redo"<<m_undoIndex<<m_undoStack.size();
    restoreState();
    m_redo = false;
}

void Circuit::copy( QPointF eventpoint )
{
    if( m_conStarted ) return;

    m_eventpoint = toGrid( eventpoint );

    QList<CompBase*> complist;
    QList<CompBase*> conlist;
    QList<QGraphicsItem*> itemlist = selectedItems();

    for( QGraphicsItem* item : itemlist )
    {
        if( item->type() == QGraphicsItem::UserType+1 ) // Component
        {
            Component* comp =  qgraphicsitem_cast<Component*>( item );
            if( comp && !comp->isHidden() && !comp->parentItem() ) complist.append( comp );
        }
        else if( item->type() == QGraphicsItem::UserType+2 ) // ConnectorLine
        {
            ConnectorLine* line =  qgraphicsitem_cast<ConnectorLine*>( item );
            Connector* con = line->connector();
            if( !conlist.contains( con ) ) conlist.append( con );
    }   }
    QString circuit;
    QStringList uids;
    for( CompBase* comp : complist ){ circuit += comp->toString().replace("Locked=\"true\" ", "").remove( QRegularExpression("tabIndex=\"\\d+\" ") ); uids << comp->getUid(); }   // Pasted unlocked
    for( CompBase* con  :  conlist ) circuit += con->toString();
    circuit += m_triggers->copyXml( uids );   // Their own single-signal triggers (§9)

    QApplication::clipboard()->setText( circuit );
}

void Circuit::paste( QPointF eventpoint )
{
    if( m_conStarted ) return;
    if( m_simulator->isRunning() ) CircuitWidget::self()->powerCircOff();

    m_busy    = true;
    m_pasting = true;

    for( QGraphicsItem*item : selectedItems() ) item->setSelected( false );

    m_deltaMove = toGrid( eventpoint ) - m_eventpoint;

    QString circuit = QApplication::clipboard()->text();

    beginUndoStep();
    m_pasteUids.clear();
    loadStrDoc( circuit );
    QString trigUndo = m_triggers->pasted( circuit, m_pasteUids );   // With the new parts' uids
    if( !trigUndo.isEmpty() ) addCompChange( "__triggers__", "triggers", trigUndo );
    endUndoStep();

    m_pasting = false;
    m_busy = false;
}

void Circuit::newconnector( Pin* startpin, bool save )
{
    if( save ) beginUndoStep();

    m_conStarted = true;

    QString type = QString("Connector");
    QString id = type+"-"+newConnectorId() ;

    m_newConnector = new Connector( type, id, startpin );
    m_connList.append( m_newConnector );

    QPoint p1 = startpin->scenePos().toPoint();
    QPoint p2 = startpin->scenePos().toPoint();
    m_newConnector->addConLine( p1.x(), p1.y(), p2.x(), p2.y(), 0 );
}

void Circuit::closeconnector( Pin* endpin, bool save )
{
    m_conStarted = false;
    m_newConnector->closeCon( endpin );
    if( save ) endUndoStep();
}

// ----- Wiring two pins (K8, specs/keyboard-input.md; shared with the CLI wire add) -----

// A straight wire segment long enough to split with a junction on the 8 px grid
bool Circuit::splittable( ConnectorLine* line )
{
    int len = qAbs( line->dx() ) + qAbs( line->dy() );
    if( len < 16 ) return false;                         // Too short to split cleanly
    return line->dx() == 0 || line->dy() == 0;           // Only straight segments
}

// Every wire of the net a pin's wire belongs to, following junction nodes (no simulation needed)
QList<Connector*> Circuit::netWires( Connector* first )
{
    QList<Connector*> wires{ first };
    for( int i=0; i<wires.size(); ++i )
    {
        for( Pin* end : { wires[i]->startPin(), wires[i]->endPin() } )
        {
            if( !end || !end->component() || end->component()->itemType() != "Node" ) continue;
            Node* node = static_cast<Node*>( end->component() );
            for( int p=0; p<3; ++p )
            {
                Pin* np = node->getPin( p );
                Connector* c = np ? np->connector() : nullptr;
                if( c && !wires.contains( c ) ) wires.append( c );
            }
        }
    }
    return wires;
}

// 1 when a leg from a pin going d runs against the way the pin faces (back into its part)
int Circuit::backwards( QString side, QPoint d )
{
    if( side == "right" ) return d.x() < 0;
    if( side == "left"  ) return d.x() > 0;
    if( side == "down"  ) return d.y() < 0;
    if( side == "up"    ) return d.y() > 0;
    return 0;
}

// Wire path from a to b through the via points. Every leg is horizontal or vertical:
// where two points differ in x and y a corner is added, leaving the start pin along its
// own direction (startVertical) and then turning at each corner
QStringList Circuit::routePoints( QPoint a, QPoint b, QList<QPoint> via, bool startVertical )
{
    QList<QPoint> target = via;
    target.append( b );

    QList<QPoint> pts{ a };
    bool vertical = startVertical;                 // Direction of the next leg
    for( QPoint p : target )
    {
        QPoint last = pts.last();
        if( p == last ) continue;
        if( p.x() != last.x() && p.y() != last.y() )   // Two legs: "vertical" then the other way,
            pts.append( vertical ? QPoint( last.x(), p.y() ) : QPoint( p.x(), last.y() ) ); // so the next turns back to "vertical"
        else vertical = ( p.x() != last.x() );           // Straight leg: the next one turns
        pts.append( p );
    }
    QStringList out;
    for( QPoint p : pts ) { out.append( QString::number( p.x() ) ); out.append( QString::number( p.y() ) ); }
    return out;
}

// The middle of a segment, on the 8 px grid: where a junction dot goes
static QPoint segmentMid( ConnectorLine* line )
{
    return toCompGrid( QPointF( ( line->p1()+line->p2() )/2 ) ).toPoint();
}

// The wire segment a junction for a wired pin goes on, and the point (*at): the first
// splittable segment of the pin's own wire, from the pin outwards; if all of them are too
// short (bug hunt IMP-022), the splittable segment of the same net whose middle is nearest
// to the pin (*ownWire false). nullptr: the pin has no wire, or no segment is long enough
ConnectorLine* Circuit::junctionLine( Pin* pin, QPoint* at, bool* ownWire )
{
    if( ownWire ) *ownWire = true;
    Connector* con = pin->connector();
    if( !con ) return nullptr;

    QList<ConnectorLine*>* lines = con->lineList();
    QList<ConnectorLine*> order;
    if( con->startPin() == pin ) for( int i=0; i<lines->size(); ++i )    order.append( lines->at( i ) );
    else                         for( int i=lines->size()-1; i>=0; --i ) order.append( lines->at( i ) );

    for( ConnectorLine* line : order )
        if( splittable( line ) ){ *at = segmentMid( line ); return line; }

    if( ownWire ) *ownWire = false;
    QPoint pos = pin->scenePos().toPoint();
    ConnectorLine* best = nullptr;
    int bestDist = INT_MAX;
    for( Connector* w : netWires( con ) )
    {
        if( w == con ) continue;
        for( ConnectorLine* line : *w->lineList() )
        {
            if( !splittable( line ) ) continue;
            QPoint mid = segmentMid( line );
            int d = ( mid-pos ).manhattanLength();
            if( d < bestDist ){ bestDist = d; best = line; *at = mid; }
        }
    }
    return best;
}

// One corner, two ways to turn: the start pin's axis first, unless that leaves the start
// pin backwards or enters the end pin from behind, through its own part (a tunnel facing
// away from its target: create-circuit #313). A junction end has no side
bool Circuit::routeStartsVertical( Pin* sp, Pin* ep )
{
    QPoint a = sp->scenePos().toPoint();
    QPoint b = ep->scenePos().toPoint();
    QString side  = sp->component()->itemType() == "Node" ? "" : sp->side();
    QString eside = ep->component()->itemType() == "Node" ? "" : ep->side();
    bool vertical = side == "up" || side == "down";
    if( a.x() != b.x() && a.y() != b.y() )
    {
        auto wrong = [&]( bool vert ){
            QPoint k = vert ? QPoint( a.x(), b.y() ) : QPoint( b.x(), a.y() );
            return backwards( side, k-a ) + backwards( eside, k-b );
        };
        if( wrong( !vertical ) < wrong( vertical ) ) vertical = !vertical;
    }
    return vertical;
}

Connector* Circuit::connectPins( Pin* pinA, Pin* pinB )
{
    if( !pinA || !pinB || pinA == pinB ) return nullptr;
    if( pinA->isBus() != pinB->isBus() ) return nullptr;
    Connector* wired = pinA->connector();
    if( wired && wired == pinB->connector() ) return nullptr;   // Already the same wire

    if( m_simulator->isRunning() ) CircuitWidget::self()->powerCircOff();  // As a mouse wire

    QPoint ptA, ptB;
    ConnectorLine* lineA = junctionLine( pinA, &ptA );
    ConnectorLine* lineB = junctionLine( pinB, &ptB );
    if( ( pinA->connector() && !lineA ) || ( pinB->connector() && !lineB ) )
    {
        qDebug() << "[Circuit] connectPins: no wire segment of the net long enough (16 px) for a junction";
        return nullptr;
    }

    if( lineA ) lineA->connectToWire( ptA );    // Starts on a dot on A's wire
    else        newconnector( pinA, true );
    Connector* con = m_newConnector;
    if( lineB ) lineB->connectToWire( ptB );    // Ends on a dot on B's wire
    else        closeconnector( pinB, true );

    if( !con || !con->startPin() || !con->endPin() || !m_connList.contains( con ) )
    {
        qDebug() << "[Circuit] connectPins: wire could not be created";
        return nullptr;
    }
    con->setPointList( routePoints( con->startPin()->scenePos().toPoint(), con->endPin()->scenePos().toPoint(),
                                    QList<QPoint>(), routeStartsVertical( con->startPin(), con->endPin() ) ) );
    return con;
}

void Circuit::deleteNewConnector()
{
    if( !m_conStarted ) return;
    removeConnector( m_newConnector );
    m_conStarted = false;

    cancelUndoStep();
}

/*void Circuit::updateConnectors()
{ for( Connector* con : m_connList ) con->updateLines(); }*/

void Circuit::addNode( Node* node )
{
    addItem( node );
    m_nodeList.append( node );
    m_compMap.insert( node->getUid(), node );
}

void Circuit::addComponent( Component* comp )
{
    addItem( comp );
    if( comp->itemType() == "Package" ) m_compList.prepend( comp );
    else                                m_compList.append( comp );
}

/*void Circuit::bom()
{
    if( m_conStarted ) return;

    QString fileName = QFileDialog::getSaveFileName( MainWindow::self()
                            , tr( "Bill Of Materials" )
                            , changeExt( m_filePath, "-bom.txt" )
                            , "(*.*)"  );
    if( fileName.isEmpty() ) return;

    QStringList bom;
    for( Component* comp : m_compList ) bom.append( comp->print() );

    QFile file( fileName );
    if( !file.open(QFile::WriteOnly | QFile::Text) )
    {
          QMessageBox::warning(0l, "Circuit::bom",
          tr("Cannot write file %1:\n%2.").arg(fileName).arg(file.errorString()));
    }
    bom.sort();

    QTextStream out(&file);
    out.setCodec("UTF-8");
    out <<  "\nCircuit: ";
    out <<  QFileInfo( m_filePath ).fileName();
    out <<  "\n\n";
    out <<  "Bill of Materials:\n\n";
    for( QString line : bom ) out << line;

    file.close();
}*/

void Circuit::mousePressEvent( QGraphicsSceneMouseEvent* event )
{
    if( event->button() == Qt::LeftButton )
    {
        if( m_conStarted ) event->accept();
        QGraphicsScene::mousePressEvent( event );

        if( !event->isAccepted() ) Linker::stopLinking(); // Click in empty place
    }
    else if( event->button() == Qt::RightButton )
    {
        if( m_conStarted ) event->accept();
        else               QGraphicsScene::mousePressEvent( event );
    }
    else if( event->button() == Qt::MidButton )
        QGraphicsScene::mousePressEvent( event );
}

void Circuit::mouseReleaseEvent( QGraphicsSceneMouseEvent* event )
{
    if( event->button() == Qt::LeftButton )
    {
        if( m_conStarted )  m_newConnector->incActLine() ;
        QGraphicsScene::mouseReleaseEvent( event );
    }
    else if( event->button() == Qt::RightButton )
    {
        if( !m_conStarted ) QGraphicsScene::mouseReleaseEvent( event );
}   }

void Circuit::mouseMoveEvent( QGraphicsSceneMouseEvent* event )
{
    m_mouseScene = event->scenePos();                      // ⌥ over a locked part: its lock mark
    updtLockHover( event->modifiers() & Qt::AltModifier );
    if( m_conStarted && !KeyboardController::self()->drawing() )   // A keyboard wire follows the cross
    {
        event->accept();
        if( event->modifiers() & Qt::ShiftModifier) m_newConnector->m_freeLine = true;
        m_newConnector->updateConRoute( 0l, event->scenePos() );
    }
    QGraphicsScene::mouseMoveEvent( event );
}

bool Circuit::event( QEvent* event )
{
    // QGraphicsScene uses Tab / Shift+Tab to move item focus before keyPressEvent sees them:
    // the keyboard controller gets them first (K4: next / previous part)
    if( event->type() == QEvent::KeyPress && m_acceptKeys
     && ( !m_conStarted || KeyboardController::self()->drawing() ) )
    {
        QKeyEvent* k = static_cast<QKeyEvent*>( event );
        if( ( k->key() == Qt::Key_Tab || k->key() == Qt::Key_Backtab )
         && KeyboardController::self()->keyPress( k ) )
        {
            k->accept();
            return true;
        }
    }
    return QGraphicsScene::event( event );
}

void Circuit::keyPressEvent( QKeyEvent* event )
{
    if( !m_acceptKeys )  // Text Component
    {
        QGraphicsScene::keyPressEvent( event );
        return;
    }
    int key = event->key();
    if( key == Qt::Key_Alt ){ updtLockHover( true ); Inspector::self()->poll( true ); }

    if( ( !m_conStarted || KeyboardController::self()->drawing() )   // K9b: its own wire
     && KeyboardController::self()->keyPress( event ) )
    {
        event->accept();
        return;
    }
    if( m_conStarted )
    {
        if( key == Qt::Key_Escape ) deleteNewConnector();
        else QGraphicsScene::keyPressEvent( event );
        return;
    }
    if( key == Qt::Key_Escape )
    {
        bool linking = Linker::m_selecComp;
        Linker::stopLinking();
        // Nothing left to cancel while the simulation runs: hand the keys back to it (D11)
        if( !linking && m_simulator->isRunning() && event->modifiers() == Qt::NoModifier )
            CircuitWidget::self()->simKeysBack();
        return;
    }
    if( event->modifiers() & Qt::AltModifier ) // Create Component shortcut
    {
        QString str = event->text();
        if( str.isEmpty() )
        {
            QGraphicsScene::keyPressEvent( event );
            return;
        }
        QHash<QString, QString> shortCuts = ComponentSelector::self()->getShortCuts();
        QStringList keys = shortCuts.values();
        if( keys.contains( str ) )
        {
            QString compNam = shortCuts.key( str );

            Component* enterItem = createItem( compNam, compNam+"-"+newSceneId() );
            if( enterItem )
            {
                QPoint cPos = QCursor::pos()-CircuitView::self()->mapToGlobal( QPoint(0,0));
                enterItem->setPos( toGrid( CircuitView::self()->mapToScene( cPos ) ) );
                addComponent( enterItem );
                saveCompChange( enterItem->getUid(), COMP_STATE_NEW, "" );
            }
        }
    }
    if( event->modifiers() & Qt::ControlModifier )
    {
        if( key == Qt::Key_C )
        {
            QRectF itemsRect = m_graphicView->selectedRect();
            copy( itemsRect.center() );
            clearSelection();
        }
        if( key == Qt::Key_X )
        {
            dropLockedSelection( tr("cut") );
            QRectF itemsRect = m_graphicView->selectedRect();
            copy( itemsRect.center() );
            removeItems();
        }
        else if( key == Qt::Key_V )
        {
            QPoint p = m_graphicView->rect().center();
            paste( m_graphicView->mapToScene( p ) );
        }
        else if( key == Qt::Key_Z )
        {
            if( event->modifiers() & Qt::ShiftModifier) redo();
            else undo();
        }
        else if( key == Qt::Key_Y ) redo();
        else if( key == Qt::Key_N ) CircuitWidget::self()->newCircuit();
        else if( key == Qt::Key_S )
        {
            if( event->modifiers() & Qt::ShiftModifier)
                 CircuitWidget::self()->saveCircAs();
            else CircuitWidget::self()->saveCirc();
        }
        else if( key == Qt::Key_O ) CircuitWidget::self()->openCirc();
        else if( key == Qt::Key_A )
        {
            for( Component* com : m_compList ) if( !com->isLocked() ) com->setSelected( true );   // Not locked ones (§10.2)
            for( Node*      nod : m_nodeList ) nod->setSelected( true );
            for( Connector* con : m_connList ) con->setSelected( true );
        }
        else if( key == Qt::Key_R || key == Qt::Key_L )
        {
            QStringList locked;
            for( Component* com : m_compList )
            {
                if( !com->isSelected() ) continue;
                if( com->isLocked() ){ locked << com->idLabel(); continue; }   // specs/parts-pane.md §10.2
                bool shift = event->modifiers() & Qt::ShiftModifier;
                if( key == Qt::Key_R ){ if( shift ) com->rotateCCW();  else com->rotateCW(); }
                else                  { if( shift ) com->slotV_flip(); else com->slotH_flip(); }
            }
            if( !locked.isEmpty() ) noteLocked( locked, key == Qt::Key_R ? tr("rotated") : tr("flipped") );
        }
        else QGraphicsScene::keyPressEvent( event );
    }
    else if( key == Qt::Key_Delete || key == Qt::Key_Backspace )
    {
        removeItems();
        QGraphicsScene::keyPressEvent( event );
    } else {
        if( !event->isAutoRepeat() ) // Deliver Key events ( switches )
        {
            QString keys = event->text();
            while( keys.size() > 0 )
            {
                QString key = keys.left( 1 );
                keys.remove( 0, 1 );
                emit keyEvent( key, true );
        }  }
        QGraphicsScene::keyPressEvent( event );
}   }

void Circuit::keyReleaseEvent( QKeyEvent* event )
{
    if( event->key() == Qt::Key_Alt ){ updtLockHover( false ); if( !Inspector::self()->shownOn() && !Inspector::self()->shownOnWire() ) Inspector::self()->clear(); }
    KeyboardController::self()->keyRelease( event );     // Shift up: a selection rectangle ends
    if( !event->isAutoRepeat()
     && !( event->modifiers() & Qt::ControlModifier ) )  // Deliver Key events ( switches )
    {
        QString keys = event->text();
        while( keys.size() > 0 )
        {
            QString key = keys.left( 1 );
            keys.remove( 0, 1 );
            emit keyEvent( key, false );
    }   }
    QGraphicsScene::keyReleaseEvent( event );
}

void Circuit::dropEvent( QGraphicsSceneDragDropEvent* event )
{
    QString id   = event->mimeData()->text();
    QString file = "file://";

    if( id.startsWith( file ) )
    {
        id.replace( file, "" ).replace("\r\n", "" ).replace("%20", " ");
#ifdef _WIN32
        if( id.startsWith( "/" )) id.remove( 0, 1 );
#endif
        QString loId = id.toLower();
        if( loId.endsWith( ".jpg") || loId.endsWith( ".png") || loId.endsWith( ".gif"))
        {
            file = id;
            id   = "Image";
            Component* enterItem = createItem( "Image", newSceneId() );
            if( enterItem )
            {
                QPoint cPos = QCursor::pos()-CircuitView::self()->mapToGlobal( QPoint(0,0));
                enterItem->setPos( CircuitView::self()->mapToScene( cPos ) );
                enterItem->setBackground( file );
                addComponent( enterItem );
                saveCompChange( enterItem->getUid(), COMP_STATE_NEW, "" );
        }   }
        else CircuitWidget::self()->loadCirc( id );
}   }

void Circuit::drawBackground( QPainter*  painter, const QRectF &rect )
{
    painter->setBrush( Theme::canvas() );
    painter->drawRect( m_scenerect );
    painter->setPen( Theme::grid() );

    // Lines at 4 + 8k, only in the exposed part (keeps SVG exports small)
    QRectF r = rect.intersected( m_scenerect );
    if( !m_hideGrid && !r.isEmpty() )
    {
        int x0 = 8*qFloor( ( r.left()-4 )/8 )+4, x1 = qCeil( r.right() );
        int y0 = 8*qFloor( ( r.top() -4 )/8 )+4, y1 = qCeil( r.bottom() );
        for( int x=x0; x<=x1; x+=8 ) painter->drawLine( QLineF( x, r.top(), x, r.bottom() ) );
        for( int y=y0; y<=y1; y+=8 ) painter->drawLine( QLineF( r.left(), y, r.right(), y ) );
    }
    drawBands( painter );
}

// ----- Wire bands (specs/wire-colors.md) -------------------------------------

// The polyline of each shown wire with a band, grouped by colour and width: each
// group is one path stroked once, so the opacity does not add up where segments
// or the wires of a net overlap (corners, dots)
static QMap<QPair<QRgb,double>, QPainterPath> bandPaths( QList<Connector*>& conns )
{
    QMap<QPair<QRgb,double>, QPainterPath> groups;
    for( Connector* con : conns )
    {
        if( !con->bandColor().isValid() ) continue;
        QList<ConnectorLine*>* lines = con->lineList();
        if( lines->isEmpty() || !lines->first()->isVisible() ) continue;
        QPainterPath& path = groups[ qMakePair( con->bandColor().rgba(), con->bandWidth() ) ];
        path.moveTo( lines->first()->p1() );
        for( ConnectorLine* l : *lines ) path.lineTo( l->p2() );
    }
    return groups;
}

void Circuit::drawBands( QPainter* painter )
{
    auto groups = bandPaths( m_connList );
    if( groups.isEmpty() ) return;
    painter->save();
    painter->setRenderHint( QPainter::Antialiasing, true );
    painter->setBrush( Qt::NoBrush );
    for( auto it = groups.begin(); it != groups.end(); ++it )
    {
        QColor color = QColor::fromRgba( it.key().first );
        painter->setPen( QPen( color, it.key().second, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin ) );
        painter->drawPath( it.value() );
    }
    painter->restore();
}

QRectF Circuit::bandsRect()
{
    QRectF rect;
    auto groups = bandPaths( m_connList );
    for( auto it = groups.begin(); it != groups.end(); ++it )
    {
        double h = it.key().second/2+1;
        rect |= it.value().boundingRect().adjusted( -h, -h, h, h );
    }
    return rect;
}

void Circuit::bandsChanged()
{
    if( m_bandsPending ) return;
    m_bandsPending = true;
    QTimer::singleShot( 0, this, [this](){   // Once, after the edit: where they were and are
        m_bandsPending = false;
        QRectF now = bandsRect();
        update( m_bandsRect | now );
        m_bandsRect = now;
    });
}

void Circuit::moveSelection( QPointF delta, bool newStep )
{
    QList<QGraphicsItem*> itemlist = selectedItems();
    QList<Connector*> conMoveList;
    QSet<Connector*>  conSeen;
    QList<Component*> compMoveList;
    QStringList lockedOut;

    if( newStep ) beginCircuitBatch();

    for( QGraphicsItem* item : itemlist )
    {
        if( item->type() == QGraphicsItem::UserType+2 )          // ConnectorLine selected
        {
            Connector* con = qgraphicsitem_cast<ConnectorLine*>( item )->connector();
            if( !conSeen.contains( con ) )
            {
                conSeen.insert( con );
                conMoveList.append( con );
                if( newStep ) addCompChange( con->getUid(), "pointList", con->pListStr() );
            }
        }
        else if( item->type() == QGraphicsItem::UserType+1 )     // Component selected
        {
            Component* comp = qgraphicsitem_cast<Component*>( item );
            if( comp->isLocked() ){ lockedOut << comp->idLabel(); continue; }   // specs/parts-pane.md §10.2
            if( newStep ) addCompChange( comp->getUid(), "Pos", comp->getPropStr("Pos") );
            compMoveList.append( comp );
            for( Pin* pin : comp->getPins() )     // Connectors attached to selected Component
            {
                if( !pin ) continue;
                Connector* con = pin->connector();
                if( con && !conSeen.contains( con ) )
                {
                    conSeen.insert( con );
                    conMoveList.append( con );
                    if( newStep ) addCompChange( con->getUid(), "pointList", con->pListStr() );
    }   }   }   }
    if( newStep )
    {
        if( m_circChange.size() ) saveChanges();     // Ends the batch
        else if( m_cicuitBatch > 0 ) m_cicuitBatch--; // Nothing to move (all locked): no step, and the batch closed
    }
    if( newStep && !lockedOut.isEmpty() ) noteLocked( lockedOut, tr("moved") );

    for( QGraphicsItem* item : itemlist )                        // Move ConnectorLines
        if( item->type() == QGraphicsItem::UserType+2 ) qgraphicsitem_cast<ConnectorLine*>( item )->moveSimple( delta );

    for( Component* comp : compMoveList ) comp->move( delta );  // Move Components selected
    for( Connector* con  : conMoveList )                        // Update Connectors
    {
        con->startPin()->isMoved();
        con->endPin()->isMoved();
    }
    // The (hidden) cross follows the moved selection — arrows, a mouse drag, the
    // rotation alignment — so Esc shows it where the parts ended up (specs/keyboard-input.md)
    KeyboardController::self()->selectionMoved( delta );
}

void Circuit::drawForeground( QPainter* painter, const QRectF& )
{
    drawLocks( painter );
    drawFlash( painter );
    KeyboardController::self()->paint( painter );
}

// ----- Locked parts (specs/parts-pane.md §10) ----------------------------------

QList<Component*> Circuit::selectedParts()
{
    QList<Component*> parts;
    for( Component* c : m_compList )
        if( c->isSelected() && !c->parentItem() && c->itemType() != "Node" ) parts.append( c );
    return parts;
}

QString Circuit::lockParts( QList<Component*> parts, bool lock )
{
    QList<Component*> todo;
    for( Component* c : parts )
        if( c && m_compList.contains( c ) && c->itemType() != "Node" && !c->parentItem() && c->isLocked() != lock ) todo.append( c );
    QString msg;
    if( todo.isEmpty() )
    {
        if( parts.isEmpty() ) msg = lock ? tr("Lock: nothing selected") : tr("Unlock: nothing selected");
        else msg = lock ? tr("Already locked") : tr("Not locked");
        qInfo().noquote() << msg;
        return msg;
    }
    beginUndoStep();
    QStringList labels;
    for( Component* c : todo )
    {
        addCompChange( c->getUid(), "Locked", c->lockedStr() );
        c->setLocked( lock );
        labels << c->idLabel();
        if( lock && c->isSelected() ) m_lockSelOk.insert( c );   // Stays selected now
    }
    calcCircuitChanges();
    endCircuitBatch();
    setChanged();
    msg = ( lock ? tr("Locked %1") : tr("Unlocked %1") ).arg( labels.join(", ") );
    qInfo().noquote() << msg;
    update();
    return msg;
}

// ----- Disabled parts (specs/part-disable.md) -----------------------------------

QString Circuit::disableParts( QList<Component*> parts, bool disable )
{
    QList<Component*> todo;
    for( Component* c : parts )
        if( c && m_compList.contains( c ) && c->itemType() != "Node" && !c->parentItem() && c->isDisabled() != disable ) todo.append( c );
    QString msg;
    if( todo.isEmpty() )
    {
        if( parts.isEmpty() ) msg = disable ? tr("Disable: nothing selected") : tr("Enable: nothing selected");
        else msg = disable ? tr("Already disabled") : tr("Not disabled");
        qInfo().noquote() << msg;
        return msg;
    }
    if( m_simulator->isRunning() || m_simulator->isPaused() ) CircuitWidget::self()->powerCircOff();   // The wiring changes
    beginUndoStep();
    QStringList labels;
    for( Component* c : todo )
    {
        addCompChange( c->getUid(), "Disabled", c->disabledStr() );
        c->setDisabled( disable );
        labels << c->idLabel();
    }
    calcCircuitChanges();
    endCircuitBatch();
    setChanged();
    msg = ( disable ? tr("Disabled %1 (not fitted)") : tr("Enabled %1") ).arg( labels.join(", ") );
    qInfo().noquote() << msg;
    update();
    return msg;
}

void Circuit::selectParts( QList<Component*> parts, bool add )
{
    m_selectingParts = true;
    if( !add ) clearSelection();
    for( Component* c : parts )
    {
        if( !c || ( !m_compList.contains( c ) && !m_nodeList.contains( (Node*)c ) ) ) continue;   // Junctions too (CLI select)
        if( c->isLocked() ) m_lockSelOk.insert( c );
        c->setSelected( true );
    }
    m_selectingParts = false;
    filterLockedSelection();                       // Prunes m_lockSelOk, updates the selection order
}

void Circuit::filterLockedSelection()
{
    if( m_selectingParts ) return;
    if( m_deleting || m_loading ){ m_selOrder.clear(); m_lockSelOk.clear(); return; }   // Parts being freed
    QList<Component*> drop;
    for( Component* c : m_compList )
    {
        if( !c->isLocked() ){ m_lockSelOk.remove( c ); continue; }
        if( !c->isSelected() ){ m_lockSelOk.remove( c ); continue; }
        if( !m_lockSelOk.contains( c ) ) drop.append( c );   // A rubber band, Cmd+A...: not a locked part
    }
    if( !drop.isEmpty() )
    {
        m_selectingParts = true;
        for( Component* c : drop ) c->setSelected( false );
        m_selectingParts = false;
    }
    updtSelOrder();
}

// The selected parts in the order they were selected: those no longer selected go, the
// newly selected ones are added (several at once, a rubber band: in reading order)
void Circuit::updtSelOrder()
{
    if( m_deleting || m_loading ){ m_selOrder.clear(); return; }
    QList<Component*> now = selectedParts();
    QList<Component*> keep;
    for( Component* c : m_selOrder ) if( now.contains( c ) ) keep << c;
    QList<Component*> added;
    for( Component* c : now ) if( !keep.contains( c ) ) added << c;
    if( added.size() > 1 )
    {
        QList<Component*> reading = KeyboardController::self()->readingOrder();
        std::stable_sort( added.begin(), added.end(), [&reading]( Component* a, Component* b ){
            return reading.indexOf( a ) < reading.indexOf( b ); } );
    }
    m_selOrder = keep+added;
}

QList<Component*> Circuit::selectionOrder()
{
    updtSelOrder();
    return m_selOrder;
}

void Circuit::noteLocked( QStringList labels, QString verb )
{
    if( labels.isEmpty() ) return;
    qInfo().noquote() << tr("%1 locked: not %2").arg( labels.join(", ") ).arg( verb );
}

bool Circuit::dropLockedSelection( QString verb )
{
    QList<Component*> locked;
    for( Component* c : m_compList ) if( c->isSelected() && c->isLocked() ) locked.append( c );
    if( locked.isEmpty() ) return false;
    QStringList labels;
    m_selectingParts = true;
    for( Component* c : locked ){ labels << c->idLabel(); c->setSelected( false ); m_lockSelOk.remove( c ); }
    m_selectingParts = false;
    noteLocked( labels, verb );
    return true;
}

bool Circuit::flashEnabled()
{
    return MainWindow::self()->settings()->value("Circuit/flashSelect", true ).toBool();
}

void Circuit::setFlashEnabled( bool on )
{
    MainWindow::self()->settings()->setValue("Circuit/flashSelect", on );
    if( !on && Circuit::self() ) Circuit::self()->stopFlash();
}

void Circuit::flashParts( QList<Component*> parts )
{
    if( !flashEnabled() ) return;
    m_flashUids.clear();
    m_flashArea = QRectF();
    for( Component* c : parts )
    {
        if( !c || !m_compList.contains( c ) ) continue;
        m_flashUids << c->getUid();
        QRectF r = c->sceneBoundingRect().adjusted( -24, -24, 24, 24 );
        m_flashArea = m_flashArea.isNull() ? r : m_flashArea.united( r );
    }
    if( m_flashUids.isEmpty() ) return;
    m_flashClock.restart();
    m_flashTimer.start();
    update( m_flashArea );
}

void Circuit::stopFlash()
{
    if( m_flashUids.isEmpty() ) return;
    m_flashTimer.stop();
    m_flashUids.clear();
    update( m_flashArea );
}

QStringList Circuit::flashing()
{
    if( m_flashUids.isEmpty() || m_flashClock.elapsed() > 450 ) return {};
    return m_flashUids;
}

void Circuit::drawFlash( QPainter* painter )
{
    if( m_flashUids.isEmpty() ) return;
    CircuitView* v = CircuitView::self();
    if( !v || painter->device() != v->viewport() ) return;   // Not in exports and captures
    double t = qMin( m_flashClock.elapsed()/450.0, 1.0 );   // 0.45 s
    double in = qMin( t/0.5, 1.0 );
    double ease = 1-( 1-in )*( 1-in )*( 1-in );             // Fast, then slowing down on the part
    double margin = 3+14*( 1-ease );
    double opacity = 0.85*( t < 0.5 ? 1.0 : 1.0-( t-0.5 )/0.5 );
    painter->save();
    painter->setRenderHint( QPainter::Antialiasing, true );
    painter->setOpacity( opacity );
    painter->setPen( QPen( Theme::highlight(), 1.8 ) );
    painter->setBrush( Qt::NoBrush );
    for( Component* c : m_compList )
    {
        if( !m_flashUids.contains( c->getUid() ) ) continue;
        QRectF r = c->sceneBoundingRect().adjusted( -margin, -margin, margin, margin );
        painter->drawRoundedRect( r, 3, 3 );
    }
    painter->restore();
}

void Circuit::updtLockHover( bool alt )
{
    QString uid;
    if( alt )
        for( Component* c : m_compList )
        {
            if( !c->isLocked() || !c->isVisible() || c->parentItem() ) continue;
            if( c->sceneBoundingRect().contains( m_mouseScene ) ){ uid = c->getUid(); break; }
        }
    if( uid == m_lockHover ) return;
    m_lockHover = uid;
    update();
}

void Circuit::drawLocks( QPainter* painter )
{
    CircuitView* v = CircuitView::self();
    if( !v || painter->device() != v->viewport() ) return;   // Not in exports and captures
    painter->save();
    painter->setRenderHint( QPainter::Antialiasing, true );
    for( Component* c : m_compList )
    {
        if( !c->isLocked() || !c->isVisible() || c->parentItem() ) continue;
        QRectF r = c->sceneBoundingRect();
        if( c->isSelected() )                      // Selected from the pane: dashed outline
        {
            QPen pen( Theme::highlight(), 1.2, Qt::DashLine );
            painter->setPen( pen );
            painter->setBrush( Qt::NoBrush );
            painter->drawRect( r.adjusted( -1, -1, 1, 1 ) );
        }
        if( c->getUid() == m_lockHover )           // ⌥ held over it: a small lock at its top right
        {
            QPointF o( r.right()-2, r.top()-4 );
            QRectF body( o.x()-6, o.y()-1, 9, 7 );
            painter->setPen( QPen( Theme::highlight(), 1.4 ) );
            painter->setBrush( Qt::NoBrush );
            painter->drawArc( QRectF( body.x()+1.5, body.y()-5, 6, 9 ), 0, 180*16 );
            painter->setBrush( Theme::highlight() );
            painter->drawRoundedRect( body, 1, 1 );
        }
    }
    painter->restore();
}

void Circuit::updatePin( ePin* epin, QString oldId, QString newId )
{
    remPin( oldId );
    Pin* pin = static_cast<Pin*>( epin );
    addPin( pin, newId );
}

void Circuit::setDrawGrid( bool draw )
{
    m_hideGrid = !draw;
    if( m_hideGrid ) MainWindow::self()->settings()->setValue( "Circuit/hideGrid", "true" );
    else             MainWindow::self()->settings()->setValue( "Circuit/hideGrid", "false" );
    update();
}

void Circuit::setChargeScale( double v )
{
    m_chargeScale = ( v > 0 ) ? v : 0;
    setChanged();
}

void Circuit::setCurrentScale( double a )
{
    m_currentScale = ( a > 0 ) ? a : 0;
    setChanged();
}

void Circuit::setAnimate( bool an )
{
    m_animate = an;
    for( Pin* pin : m_pinMap.values() ) pin->animate( an );
    update();
}

int Circuit::autoBck() { return MainWindow::self()->autoBck(); }
void Circuit::setAutoBck( int secs )
{
    m_bckpTimer.stop();
    if( secs < 1 ) secs = 0;
    else           m_bckpTimer.start( secs*1000 );

    MainWindow::self()->setAutoBck( secs );
}

#include "moc_circuit.cpp"

int Circuit::convertFontsToDefault()
{
    QMap<Component*, QString> toChange;   // Component -> new font
    for( Component* comp : m_compList )
    {
        if( comp->itemType() != "TextComponent" ) continue;
        QString font = comp->getPropStr("Font");
        QString target = ( AppFonts::normalize( font ) == AppFonts::mono() ) ? AppFonts::mono() : AppFonts::sans();
        qDebug() << "[Fonts] convert:" << comp->getUid() << "font" << font << "->" << target;
        if( font != target ) toChange[comp] = target;
    }
    if( toChange.isEmpty() ){ qDebug() << "[Fonts] convert: nothing to change"; return 0; }

    beginUndoStep();
    QMap<QString, QString> old;
    for( Component* comp : toChange.keys() )
    {
        old[comp->getUid()] = comp->getPropStr("Font");
        comp->setPropStr("Font", toChange[comp] );
    }
    calcCircuitChanges();
    for( QString uid : old.keys() ) addCompChange( uid, "Font", old[uid] );
    endCircuitBatch();
    setChanged();
    qDebug() << "[Fonts] convert: changed" << toChange.size() << "Text components";
    return toChange.size();
}
