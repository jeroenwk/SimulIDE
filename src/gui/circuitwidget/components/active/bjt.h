/***************************************************************************
 *   Copyright (C) 2018 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#ifndef BJT_H
#define BJT_H

#include "e-bjt.h"
#include "component.h"

class LibraryItem;

class BJT : public Component, public eBJT
{
    public:
        virtual void simState( StateIO& s ) override;   // Keyframes (specs/sim-control.md §4.5)
        SIM_STATE( BJT )
        BJT( QString type, QString id );
        ~BJT();
        
 static Component* construct( QString type, QString id );
 static LibraryItem* libraryItem();

        virtual void initialize() override;
        virtual void updateStep() override;
        virtual void voltChanged() override;
        virtual void stepSettled() override;

        virtual void setPnp( bool pnp ) override;

        virtual QString toString() override;   // Ratings at the model's values are left out

        void setRatingsProp( bool on );

        // Ratings check readings (specs/part-ratings.md § 3), at the present time
        double icAvg();
        double pAvg();
        double vceMax() { return m_vceMax; }

        void setModelStr( QString model );

        virtual void paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w ) override;

    private:
        enum region_t { regNone=-1, regOff=0, regActive, regSat, regBreak, regOverV, regOver, regPeak };
        region_t m_region;
        region_t m_base;        // From the voltages alone (OFF / ACTIVE / SAT / BREAKDOWN)

        // Ratings check: |IC| and the power held since m_lastT, their 100 ms averages
        void average( uint64_t t );
        double avgAt( double now, double avg, uint64_t t );
        void setRegion( uint64_t t, double icAvg, double pAvg );
        double   m_icNow, m_pNow, m_icAvg, m_pAvg, m_vceMax, m_vceNow, m_vebNow;
        uint64_t m_lastT, m_peakT;
        bool     m_peaked;
};

#endif
