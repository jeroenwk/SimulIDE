/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#ifndef INDUCTOR_H
#define INDUCTOR_H

#include "reactive.h"
#include "chargegauge.h"
#include "e-junctioncap.h"

class LibraryItem;

class Inductor : public Reactive, public GaugeOwner
{
    public:
        Inductor( QString type, QString id );
        ~Inductor();

        virtual void simState( StateIO& s ) override;   // Keyframes (specs/sim-control.md §4.5)
        SIM_STATE( Inductor )

 static Component* construct( QString type, QString id );
 static LibraryItem* libraryItem();

        double indCurrent() { return m_curSource; }   // Norton source of the companion model (relay)

        virtual void setCurrentValue( double c ) override;
        virtual void updateStep() override;
        virtual void initialize() override;
        virtual void stamp() override;

        virtual QString toString() override;   // Saturation at its defaults is left out

        // Saturation (specs/saturation-and-fet-ratings.md § 2): Isat 0 = none
        double isat() { return m_isat; }
        void setIsat( double a );
        double satDrop() { return m_satDrop*100; }     // % fall of L at Isat
        void setSatDrop( double p );
        double satFloor() { return m_satFloor*100; }   // % of L left deep in saturation
        void setSatFloor( double p );
        double lAt( double i );                         // Incremental inductance at this current (H)
        double lNow() { return lAt( indCurr() ); }

        Pin* getPin( int n ) { return m_pin[n]; }

        // Parallel (winding) capacitance across the two pins, 0 = none (costs nothing then).
        // Its current flows through its own pins: indCurr() does not include it
        double cp() { return m_cp.cj0(); }
        void setCp( double c ) { m_cp.setCj0( c ); }

        // Current display (specs/inductor-current.md)
        double indCurr() { return seriesCurrent(); }   // From pin 0 to pin 1 (A)

        double currentScale() { return m_currentScale; } // Own 100 % (A), 0 = the circuit's
        void setCurrentScale( double a );

        double maxCurrent() { return m_maxCurrent; }     // Rated current (A), 0 = not set
        void setMaxCurrent( double a );

        bool   ownCurrentRef() { return m_currentScale > 0; }
        double currentRef();          // Own CurrentScale if set, else ChargeView::iref()
        double currentLevel();        // |I| / currentRef() (may exceed 1)
        QStringList currentFlags();   // "overcurrent", "overflow"
        bool   currentShown( bool active=true ); // Display on (if active) and both pins connected
        void   chargeDisplayChanged();

        // GaugeOwner
        virtual double  gaugeLevel() override { return currentLevel(); }
        virtual bool    gaugeWarn() override;
        virtual double  gaugeTick() override;
        virtual QString gaugeText( int labelMode ) override;

        virtual void paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w ) override;

    protected:
        virtual double updtRes()  override { return ( m_isat > 0 ? m_lStamped : m_inductance )/m_tStep; }
        virtual double updtCurr() override;

        void satParams();         // m_i1 from Isat, SatDrop, SatFloor
        double m_isat = 0;        // A, 0 = no saturation
        double m_satDrop = 0.2;   // [INFERRED] between the makers' 10 and 30 %
        double m_satFloor = 0.1;  // [INFERRED] a gapped ferrite core keeps a few to some tens of %
        double m_i1 = 0;          // Knee current of L(i)
        double m_lStamped = 0;    // Inductance in the stamped admittance (H)
        int    m_satReg = -1;     // -1 none reported, 0 LINEAR, 1 SATURATED

        double m_inductance;
        double m_shownCurr = 0;       // Current at the last frame (coil colour)
        double m_shownRef  = 0;

        double m_currentScale;
        double m_maxCurrent;

        ChargeGauge* m_gauge;

        eJunctionCap m_cp;   // Constant (M = 0), never a noise default
};

#endif
