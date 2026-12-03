/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#ifndef RAIL_H
#define RAIL_H

#include "component.h"
#include "e-element.h"

class LibraryItem;
class IoPin;

class Rail : public Component, public eElement
{
    public:
        virtual void simState( StateIO& s ) override;   // Keyframes (specs/sim-control.md §4.5)
        SIM_STATE( Rail )
        Rail( QString type, QString id );
        ~Rail();

 static Component* construct( QString type, QString id );
 static LibraryItem* libraryItem();

        double volt() { return m_volt; }
        virtual double nominalVolt() override { return m_reference ? 0 : m_volt; }
        void setVolt( double v );
        // Reference (live inspection, specs/live-inspect.md): the rail drives nothing, it reads the
        // wire it is hooked to; wire voltages can be shown relative to it (⌥Tab in the popup)
        bool reference() { return m_reference; }
        void setReference( bool r );
        Pin* refPin() { return (Pin*)m_out; }

        virtual void stamp() override;
        virtual void runEvent() override;      // Supply ramp steps (Simulator::supplyRamp)

        virtual QPainterPath shape() const override;
        virtual void paint( QPainter* p, const QStyleOptionGraphicsItem* option, QWidget* widget ) override;

    private:
        double m_volt;
        bool   m_reference = false;

        IoPin* m_out;
        int  m_rampK;          // Supply ramp step, RAMP_STEPS = at full voltage
        double rampFactor();
        void updtValLabel();
        void startRamp();
};

#endif
