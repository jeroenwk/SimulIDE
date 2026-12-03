/***************************************************************************
 *   Copyright (C) 2026 by Jeroen de Zwart                                 *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#ifndef EJFET_H
#define EJFET_H

#include <QHash>

#include "e-element.h"
#include "e-junctioncap.h"

// Junction FET, the SPICE level-1 (Shichman-Hodges) model, N or P channel:
//   cut-off   VGS < Vto            ID = 0
//   linear    0 < VDS < VGS-Vto    ID = Beta·VDS·(2(VGS-Vto) - VDS)·(1 + Lambda·VDS)
//   saturated VDS > VGS-Vto        ID = Beta·(VGS-Vto)²·(1 + Lambda·VDS)
// (so IDSS = Beta·Vto² at VGS = 0), drain and source swapped when VDS < 0, plus the gate junction
// to the source and to the drain: IG = Is·(exp(V/(N·Vt)) - 1) each.
// Pins: 0 drain, 1 source, 2 gate.

struct jfetData_t{
    bool   pChannel;
    double beta;    // A/V²
    double vto;     // V, negative: pinch-off voltage (same sign convention for P channel, as in SPICE)
    double lambda;  // 1/V
    double satCur;  // A, gate junction
    double emCoef;
    double cgs, cgd; // F, gate junction capacitances at 0 V (0 = none)
    double pb, mj;   // Their junction potential and grading coefficient
    double vds, vgs, ig, ptot;   // Absolute maximum ratings (V, V reverse gate, A forward gate, W; 0 = not given)
};

class eJfet : public eElement
{
    public:
        virtual void simState( StateIO& s ) override;   // Keyframes (specs/sim-control.md §4.5)
        SIM_STATE( eJfet )
        eJfet( QString id );
        ~eJfet();

        virtual void initialize() override;
        virtual void stamp() override;
        virtual void voltChanged() override;
        virtual void noiseSources( QList<NoiseSrc>& list ) override;

        // Gate junction capacitances G-S and G-D with Pb and M (0 = none; typical 3 pF while noise is on)
        double cgs() { return m_cgs.cj0(); }
        void setCgs( double c ) { m_cgs.setCj0( c ); }
        double cgd() { return m_cgd.cj0(); }
        void setCgd( double c ) { m_cgd.setCj0( c ); }
        double pb() { return m_cgs.vj(); }
        void setPb( double v ) { m_cgs.setVj( v ); m_cgd.setVj( v ); }
        double mjg() { return m_cgs.mj(); }
        void setMjg( double m ) { m_cgs.setMj( m ); m_cgd.setMj( m ); }

        // Gate breakdown (BV, V; 0 = none): each gate junction conducts in reverse beyond -BV,
        // Is*exp((-V-BV)/(N*Vt)), like the diode's breakdown
        double bv() { return m_bvSet; }   // The typed value (0 = none: with Ratings on, BV then comes from VGS)
        void setBv( double bv ) { m_bvSet = ( bv > 0 ) ? bv : 0; applyBreakdown(); }

        // Ratings check (specs/saturation-and-fet-ratings.md § 5): with it on, a BV left at 0 is
        // 1.2 x VGS [INFERRED, as the BJT's]
        bool ratings() { return m_ratings; }
        void setRatings( bool on ) { m_ratings = on; applyBreakdown(); }
        double vdsR() { return m_vdsR; }
        void setVdsR( double v ) { m_vdsR = v > 0 ? v : 0; }
        double vgsR() { return m_vgsR; }
        void setVgsR( double v ) { m_vgsR = v > 0 ? v : 0; applyBreakdown(); }
        double igR() { return m_igR; }
        void setIgR( double a ) { m_igR = a > 0 ? a : 0; }
        double ptot() { return m_ptot; }
        void setPtot( double w ) { m_ptot = w > 0 ? w : 0; }
        // Not saved at this value: a named model's ratings; for Custom the part's defaults (a new
        // part's model), so a Custom part with other ratings saves them
        double modelRating( int i ) { return ( m_model == "Custom" ) ? m_ratInit[i] : m_ratDef[i]; }
        void keepInitRatings() { for( int i=0; i<4; ++i ) m_ratInit[i] = m_ratDef[i]; }

        bool pChannel() { return m_pChannel; }
        virtual void setPchannel( bool p ) { m_pChannel = p; m_changed = true; }

        double idss() { return m_beta*m_vto*m_vto; }
        void setIdss( double idss );

        double vto() { return m_vto; }
        void setVto( double vto );

        double lambda() { return m_lambda; }
        void setLambda( double l );

        double satCur() { return m_satCur; }
        void setSatCur( double is );

        double emCoef() { return m_emCoef; }
        void setEmCoef( double n );

        QString model() { return m_model; }
        void setModel( QString model );

 static void getModels();
 static QStringList modelNames();

    protected:
        void channel( double vgs, double vds, double* id, double* gm, double* gds );
        double limitStep( double vnew, double vold );
        double limitGate( double vnew, double vold );   // limitStep, and the breakdown side
        void junction( double v, double* i, double* g ); // One gate junction: current, conductance

        void updateVcrit();

        bool   m_pChannel;

        eJunctionCap m_cgs;
        eJunctionCap m_cgd;
        double m_beta;
        double m_vto;
        double m_lambda;
        double m_satCur;
        double m_emCoef;
        double m_bv;     // Effective (0 = none)
        double m_bvSet;  // Typed
        void applyBreakdown();
        bool   m_ratings = false;
        double m_vdsR = 0, m_vgsR = 0, m_igR = 0, m_ptot = 0;
        double m_ratDef[4]  = { 0, 0, 0, 0 };
        double m_ratInit[4] = { 0, 0, 0, 0 };
        double m_vt;     // N·kT/q
        double m_vCrit;

        double m_vgs;    // Last linearization point (N-channel equivalent voltages)
        double m_vgd;
        double m_vds;

        QString m_model;

        eElement m_aux;  // Internal pins, one per matrix term (see stamp())

 static QHash<QString, jfetData_t> m_jfets;
 static QStringList m_names;
};

#endif
