/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#ifndef PIN_H
#define PIN_H

#include "component.h"
#include "updatable.h"
#include "e-pin.h"

enum pinState_t{
    undef_state=0,
    driven_low,    // State is open high, but driven low externally
    open_low,
    open_high,
    out_low,
    out_high,
    input_low,
    input_high
};

class Connector;
class LaChannel;

class Pin : public QGraphicsItem, public ePin, public Updatable
{
    Q_INTERFACES(QGraphicsItem)

    public:
        Pin( int angle, const QPoint pos, QString id, int index, Component* parent=0, int length=8 );
        ~Pin();

        enum pinType_t{
            pinNormal=0,
            pinSocket,
            pinHeader,
        };

        enum { Type = UserType + 3 };
        int type() const override { return Type; }

        QRectF boundingRect() const override { return m_area; }

        QString pinId() { return m_id; }
        QString side();               // The way the pin faces: left / right / up / down
        
        bool unused() { return m_unused; }
        void setUnused( bool unused );

        int length() { return m_length; }
        virtual void setLength( int length );

        void setColor( QColor color ) { m_color[0] = color; }

        // Instrument leads: a wire attached to this pin is drawn in this colour (scope channel,
        // meter red / COM grey). Invalid (the default): the theme's wire colour
        void setWireColor( QColor color ) { m_wireColor = color; }
        QColor wireColor() { return m_wireColor; }
        void setPinAngle( int angle );
        int pinAngle() { return m_angle; }

        void setY( qreal y );

        void setBoundingRect( QRect area ) { m_area = area; }
        
        Component* component() { return m_component; }

        // Into the component (A). A subcircuit's pin has no stamps: the parts inside on its node
        double getCurrent() override;

        Connector* connector() { return my_connector; }
        void setConnector( Connector* c );
        void removeConnector();

        void setConPin( Pin* pin ) { m_conPin = pin; }
        Pin* conPin(){ return m_conPin; }

        Pin* connectPin( bool connect );

        QString getLabelText() { return m_labelText; }
        QGraphicsSimpleTextItem* labelItem() { return &m_label; }   // The item the name is drawn in (a child of the component)
        virtual void setLabelText( QString label, bool over=true );
        void setLabelPos();
        void setLabelColor( QColor color );
        void updateLabelColor();          // Re-apply the theme's text colour
        void setFontSize( int size );
        int  labelSizeX() { return m_labelWidth; }

        void setSpace( double s );
        double space() { return m_space; }

        void setPinId( QString id ) { m_id = id; }
        void setVisible( bool visible );

        void moveBy( int dx, int dy );

        void connectorRemoved();

        void registerEnode( eNode* enode, int n=-1 );
        void registerPinsW( eNode* enode, int n=-1 );
        
        void setIsBus( bool bus );
        bool isBus() { return m_isBus; }

        // Cut from its wire (specs/part-disable.md): a disabled part's pin joins no node,
        // as if the part were not fitted. Set by Simulator::createNodes at each start
        void setCut( bool c ) { m_cut = c; }
        bool isCut() { return m_cut; }

        void setPinType( pinType_t ty ) { m_pinType = ty; }
        pinType_t pinType() { return m_pinType; }

        void setDataChannel( LaChannel* ch ) { m_dataCannel = ch; }

        void warning( bool w );
        void animate( bool an );
        virtual void updateStep() override;

        virtual Pin* getPin() override { return this; }

        virtual void paint( QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget ) override;

        void isMoved();
        void flip( int h, int v );

    protected:
        void mousePressEvent( QGraphicsSceneMouseEvent* event ) override;

        pinType_t  m_pinType;
        pinState_t m_pinState;

        int m_angle;
        int m_length;
        int m_Hflip;
        int m_Vflip;
        int m_overScore;
        int m_labelheight;
        int m_labelWidth;
        double m_space;

        bool m_blocked;

        bool m_cut = false;
        bool m_isBus;
        bool m_unused;
        bool m_animate;
        QColor labelColor( QColor own );   // Theme colour for themed labels, else own

        int  m_labelTheme = 2;        // Label colour: 0 own, 1 Theme::text(), 2 Theme::icText()
        bool m_warning;

        double  m_opCount;

        QString m_labelText;
        
        QColor m_color[8];
        QColor m_wireColor;
        QRectF     m_area;
        Connector* my_connector;
        Component* m_component;

        // getCurrent(): the ePins whose currents it sums, found once per node layout (node and
        // its epinsGen) instead of a prefix compare on every ePin of the node at every call.
        // Mode: 0 not built, 1 own + m_curPins (a part's internal ePins), 2 m_curPins only (a
        // subcircuit's pin: what the parts inside draw), 3 own only (a subcircuit without prefix)
        void buildCurrentPins( eNode* node );
        eNode*   m_curNode = nullptr;
        uint64_t m_curGen = 0;
        int      m_curMode = 0;
        QVector<ePin*> m_curPins;
        LaChannel* m_dataCannel;    // connect to Logic Analyzer
        Pin*       m_conPin;        // Pin at the other side of connector

        QGraphicsSimpleTextItem m_label;
};

#endif
