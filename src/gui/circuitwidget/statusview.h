/***************************************************************************
 *   Part state display: the states parts report (setStatus), as badges   *
 *   above each part and its outline in the most severe state's colour     *
 ***( see copyright.txt file at root folder )*******************************/

#ifndef STATUSVIEW_H
#define STATUSVIEW_H

#include <QString>
#include <QList>
#include <QColor>
#include <QGraphicsItem>

#include "updatable.h"

class Component;
class ScriptCpu;

class StatusView : public Updatable
{
    public:
        static StatusView* self();

        struct Block { QString name; QString text; int level; };   // One reporting core of a part

        bool enabled() { return m_enabled; }
        void setEnabled( bool en );

        // The states a top-level part reports: itself (a scripted core placed on its own)
        // or each scripted core inside it (a subcircuit made of datasheet blocks)
        static QList<Block> blocks( Component* comp );
        static QString blockName( Component* inner );   // "MT7833A_supply-1" -> "supply"

        // Scripted cores of a part that report a state (history included): the part itself
        // or the cores inside a subcircuit, with their block names
        static QList<QPair<QString, ScriptCpu*>> statusCores( Component* comp );

        static QColor levelColor( int level );          // For the current canvas colour
        static QColor levelColor( int level, bool dark );

        void attach();      // Register with the current Simulator (on every simulation start)
        void clear();       // Simulation stopped: remove the badges

        virtual void updateStep() override;

    private:
        StatusView();

        bool m_enabled;
};

class StatusBadge : public QGraphicsItem       // Child of the part; draws in scene coordinates
{
    public:
        StatusBadge( Component* comp );

        enum { Type = UserType + 40 };
        int type() const override { return Type; }

        void setBlocks( const QList<StatusView::Block>& blocks );
        QRectF pillsRect() const;     // The pills, scene coordinates (empty: none shown)
        static StatusBadge* of( Component* comp );

        virtual QRectF boundingRect() const override { return m_bounds; }
        virtual void paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w ) override;

    protected:
        struct Pill { QRectF rect; QString text; int level; };

    protected:
        Component*  m_comp;
        QRectF      m_body;       // Part body, scene coordinates
        QList<Pill> m_pills;
        int         m_worst;
        QRectF      m_bounds;
};

// The DISABLED tag of a disabled part (specs/part-disable.md): a state pill in the same
// style, shown whether the simulation runs or not; a type of its own, so StatusView's
// per-frame badges never take it for theirs
class DisabledBadge : public StatusBadge
{
    public:
        DisabledBadge( Component* comp );

        enum { Type = UserType + 41 };
        int type() const override { return Type; }

        void place();                         // After a move, rotation or flip
        static DisabledBadge* of( Component* comp );
};

#endif
