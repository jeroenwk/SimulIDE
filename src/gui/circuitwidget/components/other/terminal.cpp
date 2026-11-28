/***************************************************************************
 *   Copyright (C) 2026 by Jeroen de Zwart                                 *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QPainter>
#include <QFontMetrics>
#include <QtMath>

#include "label.h"

#include "terminal.h"
#include "itemlibrary.h"
#include "pin.h"

#include "stringprop.h"

#define tr(str) simulideTr("Terminal",str)

Component* Terminal::construct( QString type, QString id )
{ return new Terminal( type, id ); }

LibraryItem* Terminal::libraryItem()
{
    return new LibraryItem(
        tr("Terminal"),
        "Connectors",
        "terminal.png",
        "Terminal",
        Terminal::construct );
}

Terminal::Terminal( QString type, QString id )
        : Component( type, id )
{
    m_area = QRect(-5,-5, 10, 10 );

    m_pin.resize(1);
    m_pin[0] = new Pin( 0, QPoint( 8, 0 ), id+"-Pin0", 0, this, 4 ); // pin end 8 px right of the circle's centre

    setShowId( false );
    setLabelPos(-16,-24, 0 );
    setLabelAuto( false );      // placeText() keeps the name upright, away from the pin

    addPropGroup( { tr("Main"), {
        new StrProp<Terminal>("Text", tr("Text"), ""
                             , this, &Terminal::text, &Terminal::setText ),
    }, 0} );

    setText( "IN" );
    setShowVal( true );
}
Terminal::~Terminal() {}

void Terminal::setText( QString t )
{
    m_text = t;
    setValLabelText( t );
    placeText();
    update();
}

void Terminal::setAngle( double angle )
{
    Component::setAngle( angle );
    placeText();
}

void Terminal::rotateAngle( double a )
{
    Component::rotateAngle( a );
    placeText();
}

// The name reads upright whatever the rotation: above the circle, or below it when the
// pin points up (as a book writes +Vout or COM over its terminal)
void Terminal::placeText()
{
    Label* l = m_valLabel;
    if( !l ) return;
    QFontMetrics fm( l->font() );
    double w = fm.horizontalAdvance( m_text ), h = fm.height();
    int r = ((int)qRound( rotation() ) % 360 + 360) % 360;
    double cy = ( r == 270 ) ? 3+h/2 : -3-h/2;     // text centre, scene axes from the circle's centre
    double sx = -w/2, sy = cy-h/2;                  // its top left corner
    double a = qDegreesToRadians( (double)-r );     // into the part's own (rotated) axes
    l->setLabelPos( QPointF( sx*qCos( a ) - sy*qSin( a ), sx*qSin( a ) + sy*qCos( a ) ) );
    l->setAngle( -r );
    l->updtLabelPos();
}

QPainterPath Terminal::shape() const
{
    QPainterPath path;
    path.addEllipse( QPointF( 0, 0 ), 5, 5 );
    return path;
}

void Terminal::paint( QPainter* p, const QStyleOptionGraphicsItem* option, QWidget* widget )
{
    Component::paint( p, option, widget );
    p->drawEllipse( QPointF( 0, 0 ), 3.5, 3.5 );
    Component::paintSelected( p );
}
