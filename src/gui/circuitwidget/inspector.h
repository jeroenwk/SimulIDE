/***************************************************************************
 *   Live inspection: ⌥ (Option / Alt) held over the canvas while the     *
 *   simulation runs turns the pointer into an eye; over a part that      *
 *   allows it, the pointer hides and a popup shows the part's voltage    *
 *   and current, with an optional mini scope. See specs/live-inspect.md  *
 ***( see copyright.txt file at root folder )*******************************/

#ifndef INSPECTOR_H
#define INSPECTOR_H

#include <vector>
#include <QString>
#include <QPoint>
#include <QWidget>
#include <QHash>
#include <QElapsedTimer>

#include "updatable.h"
#include "e-element.h"

class Component;
class Pin;
class InspectPopup;

// One row of the popup: "V B→E", "611.0 mV"; kind 'V' or 'I'
struct InspectRow
{
    QString name;
    QString value;
    char    kind;
};

// A value of a part the popup can show and trace: V a → b, or the current into a (b null)
struct InspectChannel
{
    QString name;
    char    kind;
    Pin*    a;
    Pin*    b;
};

// Samples the hovered part's channels (all its possible rows) after each solved step (simulation
// worker), at most one per `dt` of simulated time. Not part of the circuit (no keyframe state)
class InspectSampler : public eElement
{
    public:
        InspectSampler() : eElement( "inspector", false ) {}

        static constexpr int maxCh = 6;    // 3 voltage pairs + 3 pin currents
        struct Sample { uint64_t t; float val[maxCh]; };

        void setup( const QList<InspectChannel>& ch );   // GUI, worker idle: clears the samples
        void stop() { m_nCh = 0; }                       // Any time: no more samples
        void setDt( uint64_t dt ) { m_dt = dt ? dt : 1; }
        uint64_t lastTime() const { return m_count ? m_buf[ ( m_head-1+capacity ) % capacity ].t : 0; }
        int count() const { return m_count; }
        // GUI, worker idle: the samples at or after `from`, oldest first
        void copy( uint64_t from, std::vector<Sample>& out ) const;

        virtual void stepSettled() override;

        static constexpr int capacity = 4096;

    private:
        struct Ch { Pin* a; Pin* b; };
        Ch  m_ch[maxCh];
        volatile int m_nCh = 0;
        uint64_t m_dt   = 1;
        uint64_t m_next = 0;
        std::vector<Sample> m_buf;
        int m_head  = 0;      // Next write
        int m_count = 0;
};

class Inspector : public Updatable
{
    public:
        static Inspector* self();

        // Parts that get the Inspect tab: basic parts with 2 or 3 terminals
        static bool supports( Component* comp );

        void attach();   // Simulation started: register with the current Simulator
        void clear();    // Simulation stopped: popup and cursor away
        // CLI inspect --show: the popup on comp without ⌥ (at its centre, pointer untouched); null: off
        void showOn( Component* comp, bool scope=false );   // scope: as ⌥⇧ (mini scope forced)
        Component* shownOn() { return m_forced; }
        // Space while a popup with a mini scope is up: freeze / resume the scope (true: done)
        bool toggleFreeze();
        bool scopeShown();
        bool popupShown();
        // A key while a popup is up (all ⌥ keys and Space reach it first): Space freeze / resume,
        // ⌥↑ / ⌥↓ trigger level ±2 % of the range (⇧: 10 %), ⌥⌫ level back to automatic,
        // ⌥Tab / ⌥⇧Tab one shown value at a time in the scope, then back to the configured traces,
        // ⌥← / ⌥→ the simulation speed (a preset down / up)
        void keyPress( class QKeyEvent* k );
        bool frozen() { return m_frozen; }

        // Pointer or ⌥ changed (mouse move, key press / release). Cheap: no reading of values
        void poll( bool altHint=false );

        // Once per frame, the simulation worker idle: the hovered part's values and scope
        virtual void updateStep() override;

        // The popup's rows for comp, and as HTML (CLI)
        static QList<InspectRow> rows( Component* comp );
        // Every value comp can show (Show flags ignored), in row order
        static QList<InspectChannel> channels( Component* comp );
        static QString readout( Component* comp );

        // Mini scope pins: the part's main voltage (a → b) and the current into `i`
        static void scopePins( Component* comp, Pin*& a, Pin*& b, Pin*& i );
        static QString scopeName( Component* comp, char kind );   // "V C→E", "I C"
        // "20ms", "1 s", "500u" → ps; 0 = auto (empty or "auto"); -1 = invalid
        static int64_t parseSpan( QString s );

        // Popup background opacity, 10..100 % (setting Circuit/inspectOpacity, default 90)
        static int  opacity();
        static void setOpacity( int pct );

    private:
        Inspector();

        enum cursor_t { curNone=0, curEye, curBlank };
        void setCursorMode( cursor_t m );
        void placePopup();
        void stopScope();
        Component* partAt( QPoint viewportPos );

        static int m_opacity;

        cursor_t      m_cursor = curNone;
        Component*    m_target = nullptr;
        Component*    m_forced = nullptr;
        bool          m_forcedScope = false;
        bool          m_frozen = false;
        int           m_single = -1;        // ⌥Tab: the shown row traced alone (-1: the configured traces)
        QString       m_trigName;           // The trigger trace (its channel name)

        QHash<QString, double> m_levels;    // Trigger levels set with ⌥↑ / ⌥↓, by "uid:channel" (this session)
        double        m_rangeLo = 0, m_rangeHi = 0;   // The trigger trace's range at the last frame
        QElapsedTimer m_levelClock;         // Since the last level change: the dashed line for 1 s
        InspectPopup* m_popup  = nullptr;
        QPoint        m_pos;               // Pointer, viewport coordinates

        InspectSampler m_sampler;
        Component* m_scoped = nullptr;     // Part the sampler is set up for
        uint64_t   m_lastTime  = 0;        // Simulated time at the last frame
        double     m_frameSpan = 0;        // Simulated ps per frame, smoothed (auto span)
        std::vector<InspectSampler::Sample> m_samples;
};

// The Inspect tab of a part's properties: Live inspection, then Voltage / Current rows with a
// Show and a Mini scope box each, and the mini scope's span. Each change is one undo step
class InspectTab : public QWidget
{
    public:
        InspectTab( QWidget* parent, Component* comp );
};

#endif
