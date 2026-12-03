/***************************************************************************
 *   Copyright (C) 2022 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#ifndef TRIAC_H
#define TRIAC_H

#include "component.h"
#include "e-element.h"

class LibraryItem;
class eDiode;
class eResistor;

class Triac : public Component, public eElement
{
    public:
        virtual void simState( StateIO& s ) override;   // Keyframes (specs/sim-control.md §4.5)
        SIM_STATE( Triac )
        Triac( QString type, QString id );
        ~Triac();

 static Component* construct( QString type, QString id );
 static LibraryItem* libraryItem();

        virtual void initialize() override;
        virtual void stamp() override;
        virtual void updateStep() override;
        virtual void voltChanged() override;
        virtual void stepSettled() override;

        double gateRes() { return m_gateRes; }
        void setGateRes( double r ) { m_gateRes = r; m_changed = true; }

        double trigCurr() { return m_trigCurr; }
        void setTrigCurr( double c ) { m_trigCurr = c; m_changed = true; }

        double holdCurr() { return m_holdCurr; }
        void setHoldCurr( double v ) { m_holdCurr = v; m_changed = true; }

        // Gate model (specs/part-ratings.md § 5.1): "Junction" (new parts), a diode pair to MT1
        // behind GateRes; "Resistor" (circuits saved before it): GateRes alone to MT1
        QString gateStr() { return m_junction ? "Junction" : "Resistor"; }
        void setGateStr( QString g );

        // Ratings check (§ 5.2): off by default, nothing of it runs
        bool ratings() { return m_ratings; }
        void setRatings( bool on ) { m_ratings = on; m_level = -1; }
        double itRms() { return m_itRms; }
        void setItRms( double i ) { if( i > 0 ) m_itRms = i; }
        double itsm() { return m_itsm; }
        void setItsm( double i ) { if( i > 0 ) m_itsm = i; }
        double igm() { return m_igm; }
        void setIgm( double i ) { if( i > 0 ) m_igm = i; }
        double vdrm() { return m_vdrm; }
        void setVdrm( double v ) { if( v > 0 ) m_vdrm = v; }

        double mainCurrent();             // MT2 -> MT1 through the main path
        double gateCurrent();             // Into the gate pin
        double itRmsNow();                // Main current r.m.s. through a 100 ms low-pass

        virtual QString toString() override;   // Defaults of the new properties left out

        virtual void paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w ) override;

    private:
        void makeGate( bool junction );   // Creates or deletes the gate diodes
        void checkRatings( uint64_t t, double i2Avg );

        bool   m_junction;
        eNode* m_gateEnode;
        eDiode* m_gd1;      // Gate -> MT1
        eDiode* m_gd2;      // MT1 -> gate

        bool   m_ratings;
        double m_itRms, m_itsm, m_igm, m_vdrm;
        double m_iNow, m_igNow, m_vNow, m_i2Now, m_i2Avg;
        uint64_t m_lastT, m_surgeT, m_gateT;
        bool   m_surged, m_gateOver, m_over, m_overV;
        int    m_level;     // Rating state reported: -1 none / normal, 1 OVERVOLT, 2 OVER, 3 GATE OVER, 4 SURGE

        double m_gateRes;
        double m_trigCurr;
        double m_holdCurr;

        bool m_state;

        eNode*     m_midEnode;
        eResistor* m_resistor;
        eResistor* m_resistGa;

        eDiode* m_diode1;
        eDiode* m_diode2;
};

#endif
