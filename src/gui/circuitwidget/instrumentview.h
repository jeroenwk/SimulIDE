/***************************************************************************
 *   Instruments on the canvas: scopes, logic analyzers, voltmeters,       *
 *   frequency meters and probes, with their leads and lead tunnels, can   *
 *   be hidden to see the circuit alone. They keep measuring               *
 ***( see copyright.txt file at root folder )*******************************/

#ifndef INSTRUMENTVIEW_H
#define INSTRUMENTVIEW_H

class Component;

class InstrumentView
{
    public:
        static InstrumentView* self();

        bool shown() { return m_shown; }
        void setShown( bool show );

        // Parts connected in parallel that only measure. Ammeters are not included: they sit
        // in series, and hiding them would leave a gap in the drawing
        static bool isInstrument( Component* comp );

        // Test gear: a signal source (a generator, a clock, noise) wired to a Terminal, through
        // junctions only: the stimulus of a sub-circuit, not part of its drawing. Hidden with the
        // instruments, with its wires. Supplies stay: a rail on a supply terminal is drawn
        static bool isTestGear( Component* comp );

        void apply() { apply( m_shown ); } // Show or hide every instrument, lead, lead tunnel and junction dot
        void apply( bool shown );          // Same, without changing the setting (image export)

    private:
        InstrumentView();

        static bool onlyLeads( Component* comp );   // Ground or rail wired only to leads or test gear
        static bool gearWire( class Connector* con ); // A wire with test gear at one end

        bool m_shown;
};

#endif
