/***************************************************************************
 *   Copyright (C) 2026 by Jeroen de Zwart                                 *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#ifndef JFET_H
#define JFET_H

#include "e-jfet.h"
#include "component.h"
#include "partratings.h"

class LibraryItem;

class Jfet : public Component, public eJfet
{
    public:
        virtual void simState( StateIO& s ) override;   // Keyframes (specs/sim-control.md §4.5)
        SIM_STATE( Jfet )
        Jfet( QString type, QString id );
        ~Jfet();

 static Component* construct( QString type, QString id );
 static LibraryItem* libraryItem();

        virtual void initialize() override;
        virtual void updateStep() override;
        virtual void voltChanged() override;
        virtual void stepSettled() override;

        virtual void setPchannel( bool p ) override;

        virtual QString toString() override;   // Ratings at the model's values are left out
        void setRatingsProp( bool on );
        double igAvg();      // Forward gate current, 100 ms average (A)
        double pAvg();
        double vdsMax() { return m_vdsMax; }

        QString modelStr() { return m_model; }
        void setModelStr( QString model );

        double vp() { return m_pChannel ? -m_vto : m_vto; }   // Pinch-off VGS with its real sign
        void setVp( double v ) { setVto( m_pChannel ? -v : v ); }

        virtual void paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w ) override;

    private:
        enum region_t { regNone=-1, regOff=0, regActive, regOhmic, regOverV, regBreak, regOver };
        region_t m_region;
        region_t m_base;     // From the voltages alone

        void setRegion( uint64_t t, double igAvg, double pAvg );
        PartRatings m_rat;   // iNow: the forward gate current
        double m_vdsMax = 0, m_vdsNow = 0, m_vgrNow = 0, m_igRev = 0;
};

#endif
