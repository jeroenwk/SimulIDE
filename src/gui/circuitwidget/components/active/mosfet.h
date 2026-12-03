/***************************************************************************
 *   Copyright (C) 2016 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#ifndef MOSFET_H
#define MOSFET_H

#include "e-mosfet.h"
#include "component.h"
#include "partratings.h"

class eDiode;
class eNode;

class LibraryItem;

class Mosfet : public Component, public eMosfet
{
    public:
        Mosfet( QString type, QString id );
        ~Mosfet();

        virtual void simState( StateIO& s ) override;   // Keyframes (specs/sim-control.md §4.5)
        SIM_STATE( Mosfet )

 static Component* construct( QString type, QString id );
 static LibraryItem* libraryItem();

        virtual void initialize() override;
        virtual void updateStep() override;
        virtual void voltChanged() override;
        virtual void stepSettled() override;

        virtual void setPchannel( bool p ) override;
        virtual void setDepletion( bool d ) override;
        virtual void stamp() override;

        virtual QString toString() override;   // Model Custom and ratings at their defaults are left out

        void setModelStr( QString model );      // A named model sets the channel, capacitances, ratings

        // Ratings check (specs/saturation-and-fet-ratings.md § 4)
        bool ratings() { return m_ratings; }
        void setRatings( bool on );
        double vdsR() { return m_vdsR; }
        void setVdsR( double v );
        double vgsR() { return m_vgsR; }
        void setVgsR( double v ) { m_vgsR = v > 0 ? v : 0; }
        double idR() { return m_idR; }
        void setIdR( double a ) { m_idR = a > 0 ? a : 0; }
        double idmR() { return m_idmR; }
        void setIdmR( double a ) { m_idmR = a > 0 ? a : 0; }
        double ptot() { return m_ptot; }
        void setPtot( double w ) { m_ptot = w > 0 ? w : 0; }

        double idAvg();
        double pAvg();
        double vdsMax() { return m_vdsMax; }
        double bodyCurrent();   // Body diode, source -> drain for N channel (A); 0 without it

        virtual void paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w ) override;

    private:
        enum region_t { regNone=-1, regOff=0, regActive, regOhmic, regOverV, regAval, regOver, regPeak };
        region_t m_region;
        region_t m_base;        // From the voltages alone (OFF / ACTIVE / OHMIC)

        void setRegion( uint64_t t, double idAvg, double pAvg );
        void makeBody( bool on );   // The body diode, while Ratings is on
        void bodyData();            // Its breakdown from VDS

        bool   m_ratings = false;
        double m_vdsR = 0, m_vgsR = 20, m_idR = 0, m_idmR = 0, m_ptot = 0;
        double m_ratDef[5] = { 0, 20, 0, 0, 0 };   // The last named model's (Custom keeps them): not saved at these
        PartRatings m_rat;
        double m_vdsMax = 0, m_vdsNow = 0, m_vgsNow = 0, m_bodyNow = 0;
        eDiode* m_body = nullptr;
};

#endif
