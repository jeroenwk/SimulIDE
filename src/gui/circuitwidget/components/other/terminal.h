/***************************************************************************
 *   Copyright (C) 2026 by Jeroen de Zwart                                 *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#ifndef TERMINAL_H
#define TERMINAL_H

#include "component.h"

class LibraryItem;

// A circuit's input or output terminal, drawn as in a book: a small open circle at the
// end of a wire with its name beside it (+Vout, IN, COM). It is only a drawing: one pin,
// no element, so it never changes a simulation. A test source or load hung on it is test
// gear (InstrumentView hides it with the instruments).
class Terminal : public Component
{
    public:
        Terminal( QString type, QString id );
        ~Terminal();

 static Component* construct( QString type, QString id );
 static LibraryItem* libraryItem();

        QString text() { return m_text; }
        void setText( QString t );

        virtual void setAngle( double angle ) override;
        virtual void rotateAngle( double a ) override;

        virtual QPainterPath shape() const override;
        virtual void paint( QPainter* p, const QStyleOptionGraphicsItem* option, QWidget* widget ) override;

    private:
        void placeText();

        QString m_text;
};

#endif
