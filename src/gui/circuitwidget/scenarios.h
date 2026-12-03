/***************************************************************************
 *   Scenarios (specs/scenarios.md): named sets of a circuit's control     *
 *   settings (switches, sources on / off, dials, disabled parts), saved   *
 *   with the circuit and applied in one undo step                         *
 ***( see copyright.txt file at root folder )*******************************/

#ifndef SCENARIOS_H
#define SCENARIOS_H

#include <QObject>
#include <QString>
#include <QStringList>
#include <QList>

class Component;

struct ScenarioSetting
{
    QString comp;      // Part uid
    QString prop;      // Property name (one of Scenarios::controlProps())
    QString value;
};

struct Scenario
{
    QString name;
    QString desc;
    QList<ScenarioSetting> settings;
    QStringList disabled;   // Uids of the parts disabled in it; every other part is fitted
};

class Scenarios : public QObject
{
    Q_OBJECT
    public:
        Scenarios( QObject* parent=nullptr );

 static Scenarios* self();   // The current circuit's

 static QStringList controlProps();    // The properties a scenario captures, on any part that has them

        const QList<Scenario>& list() { return m_list; }
        int indexOf( const QString& name );

        // Edits: one undo step each, the circuit marked changed
        QString save( const QString& name, const QString& desc="" );   // Capture now; replaces one of that name
        QString apply( const QString& name );                          // Set the parts; "" when unknown
        bool rename( const QString& name, const QString& newName );
        bool setDesc( const QString& name, const QString& desc );
        bool edit( const QString& name, const QString& newName, const QString& desc );   // Both, one undo step
        bool remove( const QString& name );
        bool move( const QString& name, int delta );                   // In the list order

        struct Row { QString part, prop, value, now; };   // A setting, as the Edit dialog lists it
        QList<Row> rows( const Scenario& s );   // Each setting and its value now; "Fitted" for disabled parts
        Scenario capture( const QString& name, const QString& desc );   // The controls now, not stored

        bool matches( const Scenario& s );   // Every setting equals the circuit now (the active one)
        QStringList differences( const Scenario& s );   // "SW_Rd: Toggled false → true", ...

        // Saved with the circuit as <scenarios>; undo holds the whole block
        QString toXml();
        void restoreXml( const QString& xml );
        void fromDoc( const QString& doc );
        void clear();

    signals:
        void changed();

    private:
        void edited( const QString& undoXml );
        static QList<Component*> parts();   // Top-level parts (not junctions)

        QList<Scenario> m_list;
};

#endif
