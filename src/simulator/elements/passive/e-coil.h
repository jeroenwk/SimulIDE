/***************************************************************************
 *   Copyright (C) 2022 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#ifndef ECOIL_H
#define ECOIL_H

#include "e-resistor.h"

class eNode;

class eCoil : public eResistor
{
    public:
        virtual void simState( StateIO& s ) override;   // Keyframes (specs/sim-control.md §4.5)
        SIM_STATE( eCoil )
        eCoil( int i, int s, int t, double h, double r, QString id );
        ~eCoil();

        virtual void initialize() override;
        virtual void stamp() override;
        void stampCoil();

        void addIductor( eCoil* coil, double g ); // An inductor that induces a current in this coil
        void stampCurrent( double deltaCurr );
        void setAdmit( double a ) { m_admit = a; }
        void setBaseInd( double i ) { inductance = i*relation*relation; }
        // Winding resistance (ohm), half in each of the two series resistors (1 mOhm each when 0)
        void setWindingRes( double r ) { double a = 1/( 1e-3 + r/2 ); m_resistor0.setAdmit( a ); m_resistor1.setAdmit( a ); }

        void setEnode( int n, eNode* e );

        double getVolt();
        double current();   // Through the coil, from its first pin to its second (A)

        int index;
        int sign;
        int size;
        double relation;
        double inductance;

    private:
        double m_currSource;

        eResistor m_resistor0;
        eResistor m_resistor1;

        eNode* m_enode0;
        eNode* m_enode1;
};

#endif
