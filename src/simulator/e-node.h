/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#ifndef ENODE_H
#define ENODE_H

#include<QHash>

class ePin;
class eElement;

class eNode
{
    public:
        eNode( QString id );
        ~eNode();

        QString itemId() { return m_id; }
        QStringList callbackIds();      // Elements called when its voltage changes, in order (CLI)

        void addEpin( ePin* epin );
        void remEpin( ePin* epin );
        // Changes whenever an ePin joins or leaves this node, from a counter shared by all nodes:
        // a cache keyed on (node, epinsGen) is never fooled by a new node at a reused address
        uint64_t epinsGen() const { return m_epinsGen; }
        void clear();

        void voltChangedCallback( eElement* el );
        void remFromChangedCallback( eElement* el );

        void addToNoLinList( eElement* el );
        //void remFromNoLinList( eElement* el );

        void addConnection( ePin* epin, int node );
        void stampAdmitance( ePin* epin, double admit );

        void addSingAdm( ePin* epin, int node, double admit );
        void stampSingAdm( ePin* epin, double admit );

        void createCurrent( ePin* epin );
        void stampCurrent( ePin* epin, double current );

        int  getNodeNumber() { return m_nodeNum; }
        void setNodeNumber( int n ) { m_nodeNum = n; }

        void setNodeGroup( int n ){ m_nodeGroup = n; }

        double getVolt() { return m_volt; }
        void   setVolt( double volt );
        void   restoreVolt( double v ) { m_volt = v; }   // A keyframe's voltage: no callbacks (Simulator::syncAfterRestore)
        //bool voltchanged() { return m_voltChanged; }
        //void setVoltChanged( bool changed ){ m_voltChanged = changed; }

        void initialize();
        void stampMatrix();

        void setSingle( bool single ) { m_single = single; } // This eNode can calculate it's own Volt
        //void setSwitched( bool switched ){ m_switched = switched; } // This eNode has switches attached

        void updateConnectors();

        QList<ePin*> getEpins() { return m_ePinList; }

        // Current from this node into the element through epin (A), from the
        // admitances and currents the element stamped. Sums to 0 over all pins.
        double pinCurrent( ePin* epin );
        double othersCurrent( ePin* epin, double* gMax );   // KCL: what flows into every other stamp here
        double currentExcept( const QString& prefix );   // Into the elements not of that id prefix
        bool   hasStamps( ePin* epin );   // epin stamped anything here (false: passive pin)

        QList<int> getConnections();

        // Keyframes (specs/sim-control.md §4.5): the voltage and every stamped value; loading
        // marks the node changed, so the next solve restamps the matrix from them
        void simState( class StateIO& s );

        eNode* nextCH;

    private:
        class Connection
        {
            public:
                Connection( ePin* e, int n=0, double v=0 ){ epin = e; node = n; value = v; }
                ~Connection(){;}

                Connection* next;
                ePin*  epin;
                int    node;
                double value;
        };
        class CallBackElement
        {
            public:
                CallBackElement( eElement* el ) { element = el; }
                ~CallBackElement(){;}

                CallBackElement* next;
                eElement* element;
        };

        inline void changed();

        inline void solveSingle();

        void clearElmList( CallBackElement* first );
        void clearConnList( Connection* first );

        QString m_id;

        QList<ePin*> m_ePinList;
        uint64_t m_epinsGen = 0;
        static uint64_t s_epinsGen;

        CallBackElement* m_voltChEl;
        CallBackElement* m_nonLinEl;

        Connection* m_firstAdmit;   // Stamp full admitance in Admitance Matrix
        Connection* m_firstSingAdm; // Stamp single value   in Admitance Matrix
        Connection* m_firstCurrent; // Stamp value in Current Vector
        Connection* m_nodeAdmit;

        QList<int> m_nodeList;

        double m_totalCurr;
        double m_totalAdmit;
        double m_volt;

        int m_nodeNum;
        int m_nodeGroup;

        bool m_currChanged;
        bool m_admitChanged;
        bool m_voltChanged;
        bool m_changed;
        bool m_single;
        //bool m_switched;
};
#endif

