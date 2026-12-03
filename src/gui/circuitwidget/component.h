/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#ifndef COMPONENT_H
#define COMPONENT_H

#include <QGraphicsItem>
#include <QCursor>
#include <QHash>
#include <QGraphicsSceneMouseEvent>

#include "compbase.h"
#include "updatable.h"

class Pin;
class eNode;
class Label;
class Connector;
class ConnectorLine;
class Linker;

class StateLog;
class ComProperty;

class Component : public CompBase, public QGraphicsItem, public Updatable
{
    Q_INTERFACES( QGraphicsItem )

    public:
        void openProperties() { slotProperties(); }   // CLI: view props
        QRectF boundingRect() const override { return QRectF( m_area.x()-2, m_area.y()-2, m_area.width()+4, m_area.height()+4 ); }

        Component( QString type, QString id );
        ~Component();

        virtual bool setPropStr( QString prop, QString val ) override;
 static void substitution( QString &propName );

        enum { Type = UserType + 1 };
        int type() const override { return Type; }

        QPointF position() { return pos(); }
        void setPosition( QPointF pos ) { setPos( pos ); }

        double getAngle() { return rotation(); }
        virtual void setAngle( double angle ) { setRotation( angle ); }

        QString idLabel();
        virtual void setIdLabel( QString id );

        Label* valLabel() { return m_valLabel; }
        Label* idLabelItem() { return m_idLabel; }
        QRectF area() const { return m_area; }

        bool showId() { return m_showId; }
        void setShowId( bool show );

        QPointF getIdPos();
        void setIdPos( QPointF p );

        int getIdRot();
        void setIdRot( int r );

        void setLabelPos( float x, float y, int rot=0 );
        void updtLabelPos();

        bool showVal() { return m_showVal; }
        void setShowVal( bool show );

        QPointF getValPos();
        virtual void setValPos( QPointF p );

        int  getValRot();
        void setValRot( int r );

        void setValLabelPos( float x, float y, int rot );
        void updtValLabelPos();

        void setValLabelText( QString t );
        QString getValLabelText();

        // Name and value on one line beside the part (specs/label-layout.md)
        bool labelAuto() { return m_labelAuto; }
        void setLabelAuto( bool a );
        void labelMovedByHand();   // A label was dragged or rotated: manual placement
        void layoutLabels();       // Queue the automatic layout (runs from the event loop)

        // Part state shown on the canvas by StatusView (GUI thread). Level: -1 none, else statusLevel_t
        enum statusLevel_t { stOff=0, stOn, stWait, stFault };   // Ordered by severity
        void setStatus( QString text, int level ) { m_statusText = text; m_statusLevel = level; }
        QString statusText()  { return m_statusText; }
        int     statusLevel() { return m_statusLevel; }
        static QString statusLevelStr( int level );               // "off", "on", "wait", "fault", ""

        // Operating state of a built-in part (BJT, MOSFET, SCR...): see docs/PART_STATES.md
        StateLog* stateLog() { return m_showState ? m_stateLog : nullptr; }   // nullptr: none, or hidden
        StateLog* stateLogAny() { return m_stateLog; }   // Shown or not (triggers watch it either way)
        bool showState() { return m_showState; }
        void setShowState( bool s ) { m_showState = s; }

        QString showProp();

        // K7: the property typed values go to: the shown property when it is a
        // double / int property (a part without a numeric shown value takes none)
        virtual QString valueProperty();
        void setShowProp( QString prop );

        bool isGraphical() { return m_graphical; }

        // Locked parts (specs/parts-pane.md §10): the mouse passes through them, Tab, Space
        // and Cmd+A skip them, they are not moved, rotated, flipped or deleted. Saved as
        // Locked="true" (only when locked); copies are pasted unlocked
        bool isLocked() { return m_locked; }
        void setLocked( bool l );
        QString lockedStr() { return m_locked ? "true" : ""; }
        void setLockedStr( QString s ) { setLocked( s == "true" ); }
        bool lockRefused( QString verb );   // Locked: a note in Messages ("R1 locked: not rotated"), true

        // Disabled parts (specs/part-disable.md): "not fitted". Drawn grey with a DISABLED tag;
        // at the next simulation start its pins are cut from their wires (Pin::setCut), as a
        // board with the part removed. Saved as Disabled="true" (only when disabled)
        bool isDisabled() { return m_disabled; }
        void setDisabled( bool d );
        QString disabledStr() { return m_disabled ? "true" : ""; }
        void setDisabledStr( QString s ) { setDisabled( s == "true" ); }
        void updateDisabledTag();           // Re-place the tag after a move, rotation or flip

        // Tab order (specs/parts-pane.md §12): 0 = none (reading order, after the indexed
        // parts); saved as tabIndex="N" only when set; copies are pasted without it
        int  tabIndex() { return m_tabIndex; }
        void setTabIndex( int i ) { m_tabIndex = i < 0 ? 0 : i; }
        QString tabIndexStr() { return m_tabIndex > 0 ? QString::number( m_tabIndex ) : ""; }
        void setTabIndexStr( QString s ) { setTabIndex( s.toInt() ); }

        // BOM fields (specs/parts-pane.md §3.1): group BOM, after the part's own groups
        // (Circuit::createItem adds it); empty ones are not saved
        void addBomProps();
        QString bomMfr()      { return m_bomMfr; }
        void setBomMfr( QString s )      { m_bomMfr = s; }
        QString bomMpn()      { return m_bomMpn; }
        void setBomMpn( QString s )      { m_bomMpn = s; }
        QString bomSupplier() { return m_bomSupplier; }
        void setBomSupplier( QString s ) { m_bomSupplier = s; }
        QString bomSpn()      { return m_bomSpn; }
        void setBomSpn( QString s )      { m_bomSpn = s; }
        QString bomNotes()    { return m_bomNotes; }
        void setBomNotes( QString s )    { m_bomNotes = s; }

        // Live inspection (specs/live-inspect.md): ⌥ held over the part while the simulation
        // runs shows its voltage and current in a popup (Inspector). Group Inspect, before BOM
        // (Circuit::createItem adds it to the parts Inspector::supports); defaults not saved
        void addInspectProps();
        bool inspectOn()  { return m_inspectOn; }
        void setInspectOn( bool b )  { m_inspectOn = b; }
        bool inspectV()   { return m_inspectV; }
        void setInspectV( bool b )   { m_inspectV = b; }
        bool inspectI()   { return m_inspectI; }
        void setInspectI( bool b )   { m_inspectI = b; }
        bool inspectVScope() { return m_inspectVScope; }      // In the popup's mini scope
        void setInspectVScope( bool b ) { m_inspectVScope = b; }
        bool inspectIScope() { return m_inspectIScope; }
        void setInspectIScope( bool b ) { m_inspectIScope = b; }
        QString inspectSpan() { return m_inspectSpan; }       // Mini scope span: "" = auto, "20ms"
        void setInspectSpan( QString s ) { m_inspectSpan = s.trimmed(); }

        QString shownProperty() { return m_showProperty; }   // The value label's property, shown or not

        QPointF boardPos() { return m_boardPos; }
        void    setBoardPos( QPointF pos ) { m_boardPos = pos; }

        QPointF circPos() { return m_circPos; }
        void    setCircPos( QPointF pos ) { m_circPos = pos; }

        double boardRot() { return m_boardRot; }
        void   setBoardRot( double rot ) { m_boardRot = rot; }

        double circRot() { return m_circRot; }
        void   setCircRot( double rot ) { m_circRot = rot; }

        int  boardVflip() { return m_boardVflip; }
        void setBoardVflip( int vf ) { m_boardVflip = vf; }

        int  boardHflip() { return m_boardHflip; }
        void setBoardHflip( int hf ) { m_boardHflip = hf; }

        int  circVflip() { return m_circVflip; }
        void setCircVflip( int vf ) { m_circVflip = vf; }

        int  circHflip() { return m_circHflip; }
        void setCircHflip( int hf ) { m_circHflip = hf; }

        int  hflip() { return m_Hflip; }

        // Voltage a source is set to (V), 0 for anything else: the charge display's 100 %
        virtual double nominalVolt() { return 0; }
        virtual void setHflip( int hf );

        int  vflip() { return m_Vflip; }
        void setVflip( int vf );

        bool isMainComp() { return m_isMainComp; }
        void setMainComp( bool m ) { m_isMainComp = m; }

        virtual std::vector<Pin*> getPins() { return m_pin; }

        // Keyboard input (specs/keyboard-input.md K3): every part has a selected pin.
        // Auto (never chosen): the topmost pin, then the rightmost; kept through rotation and flips
        std::vector<Pin*> pinsClockwise();   // Visible pins, clockwise on screen around their centre
        Pin* selectedPin();                  // nullptr: no visible pins, or a junction
        void setSelectedPin( Pin* pin, bool manual );
        Pin* stepSelectedPin( int dir );     // +1 next clockwise, -1 previous; becomes manual
        bool selectedPinManual() { return m_selPinManual; }

        //QString print();

        virtual bool isHidden() override { return m_hidden; }
        virtual void setHidden( bool hid, bool hidArea=false, bool hidLabel=false );

        virtual QString background() { return m_background; }
        virtual void setBackground( QString bck );

        virtual void registerEnode( eNode*, int n=-1 ) {;}

        virtual void pinMessage( int ){;}

        virtual void move( QPointF delta ) { setPos( pos() + delta ); moveSignal(); }//emit moved(); }
        void moveTo( QPointF pos ){ setPos( pos ); moveSignal(); }//emit moved(); }

        virtual void moveSignal();

        virtual void rotateAngle( double a );

        virtual void remove();

        virtual void setflip();

        void deletePin( Pin* pin );
        void addSignalPin( Pin* pin );
        void remSignalPin( Pin* pin );

        virtual void paint( QPainter* painter, const QStyleOptionGraphicsItem*, QWidget* ) override;
        virtual void updateLabelColors();   // Re-apply the theme's label colours

        virtual QVariant itemChange( GraphicsItemChange change, const QVariant &value ) override;
        // Link components
        virtual void setLinkedValue( double v, int i=0 ){;}
        virtual void setLinkedString( QString str, int i=0 ){;}
        virtual bool setLinkedTo( Linker* li );
        bool isLinked() { return m_linkedTo != nullptr; }

        bool m_isLinker;
        int m_linkNumber;

 static bool m_boardMode;

    public slots:
        virtual void contextMenu( QGraphicsSceneContextMenuEvent* event, QMenu* menu );
        void rotateCW();
        void rotateCCW();
        void slotH_flip();
        void slotV_flip();

    protected slots:
        virtual void slotProperties();
        void rotateHalf();
        void slotRemove();
        void slotGroup();
        void slotCopy();
        void slotCut();

    protected:
        void mousePressEvent( QGraphicsSceneMouseEvent* event ) override;
        void mouseMoveEvent( QGraphicsSceneMouseEvent* event ) override;
        void mouseReleaseEvent( QGraphicsSceneMouseEvent* event ) override;
        void contextMenuEvent( QGraphicsSceneContextMenuEvent* event ) override;
        void mouseDoubleClickEvent( QGraphicsSceneMouseEvent* event ) override;

        void paintSelected( QPainter* );

        virtual void findHelp(){;}

        bool m_isMainComp;
        bool m_graphical;
        bool m_locked = false;
        bool m_disabled = false;
        int  m_tabIndex = 0;
        Qt::MouseButtons m_lockButtons = Qt::AllButtons;   // Accepted before locking
        QHash<QGraphicsItem*, QCursor> m_lockCursors;     // Cursors of its items before locking (put back on unlock)
        QList<QGraphicsItem*> lockItems();                 // Its items that show a cursor: not pins or controls
        QString m_bomMfr, m_bomMpn, m_bomSupplier, m_bomSpn, m_bomNotes;
        bool m_inspectOn = true;
        bool m_inspectV  = true;
        bool m_inspectI  = true;
        bool m_inspectVScope = false;
        bool m_inspectIScope = false;
        QString m_inspectSpan;
        void lockedMenu( QGraphicsSceneContextMenuEvent* event );
        bool m_showId;
        bool m_showVal;

        QString m_statusText;
        int     m_statusLevel;

        // A part that reports states calls enableStates() in its constructor and lists
        // showStateProp() among its properties, then reportState() from the simulation thread
        // (normally in eElement::stepSettled(), with the step's settled voltages)
        void enableStates( bool show );
        ComProperty* showStateProp();
        void reportState( QString text, int level );
        void clearStates();                  // In initialize(): a new run

        StateLog* m_stateLog = nullptr;
        bool      m_showState = true;
        bool m_moving;
        bool m_warning;
        bool m_crashed;
        bool m_hidden;

        QPointF m_boardPos;
        QPointF m_circPos;
        double  m_boardRot;
        double  m_circRot;
        int     m_boardHflip;
        int     m_boardVflip;
        int     m_circHflip;
        int     m_circVflip;

        QString m_showProperty; // Property shown in val Label

        double  m_opCount;
        
        int m_Hflip;
        int m_Vflip;

 static int m_error;

        Linker* m_linkedTo;

        QString m_background;   // BackGround Image path
        QPixmap* m_backPixmap;  // Background Pixmap

        QColor  m_color;
        QRectF  m_area;         // bounding rect
        QPointF m_eventpoint;

        Label* m_idLabel;
        Label* m_valLabel;

        void doLayoutLabels();
        bool    m_labelAuto;        // Labels placed automatically (saved as labelAuto)
        bool    m_labelsQueued;     // A layout is queued
        QPointF m_idDefPos;         // Part's default label positions (setLabelPos, setValLabelPos)
        QPointF m_valDefPos;
        int     m_idDefRot;
        int     m_valDefRot;


        std::vector<Pin*> m_pin;
        Pin* m_selPin;          // Keyboard: selected pin (nullptr: auto, not chosen yet)
        bool m_selPinManual;
        QList<Pin*> m_signalPin;

        //QGraphicsItemGroup* m_group;
};

typedef Component* (*createItemPtr)( QString type, QString id );

#endif
