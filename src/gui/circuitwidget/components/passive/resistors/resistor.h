/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#ifndef RESISTOR_H
#define RESISTOR_H

#include "e-resistor.h"
#include "comp2pin.h"
#include "e-junctioncap.h"

#include <functional>

class LibraryItem;

// Power rating and overheating (specs/resistor-heat.md). Power is only a rating; with
// Overheat on, the body's heat follows the dissipated power (one stage, exact between solves,
// no steps of its own: the Fuse's design) and the part reports OK / HOT / BURNT, and burns open.
// With Overheat off (the default) nothing of this runs: no callbacks, events, state or frames.
class Resistor : public Comp2Pin, public eResistor
{
    public:
        Resistor( QString type, QString id );
        ~Resistor();

        virtual void simState( StateIO& s ) override;   // Keyframes (specs/sim-control.md §4.5)
        SIM_STATE( Resistor )

 static Component* construct( QString type, QString id );
 static LibraryItem* libraryItem();

        // Parallel (parasitic) capacitance across the two pins, 0 = none (costs nothing then).
        // Its current flows through its own pins: the resistor's current (V/R) does not include it
        double cp() { return m_cp.cj0(); }
        void setCp( double c ) { m_cp.setCj0( c ); }

        virtual void paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w ) override;
        virtual QString toString() override;   // Heat properties at their defaults are left out
        virtual void contextMenu( QGraphicsSceneContextMenuEvent* event, QMenu* menu ) override;

        virtual void initialize() override;
        virtual void stamp() override;
        virtual void voltChanged() override;
        virtual void runEvent() override;
        virtual void updateStep() override;

        double resistance() { return m_r; }             // The value, also while burnt open
        void setResistance( double r );

        double power() { return m_power; }               // Rating, W
        void setPower( double p );
        bool overheat() { return m_heatOn; }
        void setOverheat( bool on );
        double tau() { return m_tauSet; }                // s, 0 = from the rating
        void setTau( double t );
        double tauUsed();
        double burnAt() { return m_burnAt; }             // × rated power (steady), 0 = never
        void setBurnAt( double b );
        bool burntProp() { return m_burnt; }
        void setBurntProp( bool b );

        // For the CLI (read)
        double heatNow();                                // Heat in units of the rating's (1 = rated)
        double burntAt() { return m_burntAt; }           // s, -1 if not burnt
        int    heatLevel() { return m_level; }

    protected:
        eJunctionCap m_cp;   // Constant (M = 0), never a noise default

    private:
        void setConsts();
        void heatChange( std::function<void()> change );
        void powerNow( uint64_t t );
        void integrate( uint64_t t );
        void flush( uint64_t t );
        void schedule( uint64_t t, uint64_t at );
        void planNext( uint64_t t );
        void updateState( uint64_t t );
        void burn( uint64_t t, bool bySim );
        void repair();
        double nextUp();                                 // Next heat level above: 1 or BurnAt
        double timeToLevel( double u, double level );

        double m_r = 100;          // Ω
        double m_power = 0.25;     // W
        bool   m_heatOn = false;
        double m_tauSet = 0;
        double m_burnAt = 4;

        double   m_tau = 1;        // s, in use
        double   m_invTau = 1, m_invP = 4;   // 1/τ, 1/rating: no division per call
        uint64_t m_h = 1;          // ps: longest interval between exact updates (τ/50)
        double   m_th = 0;         // Heat: steady value = mean P / rating
        uint64_t m_tFlush = 0, m_tPrev = 0;
        double   m_u = 0;          // P / rating since m_tPrev
        double   m_S = 0;          // ∫u dt since m_tFlush
        double   m_predU = 0;      // u the pending overload event was planned for (0: none)
        int      m_level = -1;     // 0 OK, 1 HOT, 2 BURNT
        bool     m_burnt = false;
        bool     m_burntBySim = false;
        double   m_burntAt = -1;
        double   m_burnP = 0;      // W: mean power over the last τ when it burnt (θ × rating)
        bool     m_msgPending = false;
        bool     m_repaint = false;
};

#endif

