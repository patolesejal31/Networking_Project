#include <iostream>
#include <iomanip>
#include <vector>
#include <string>
#include <sstream>
#include <fstream>

#include "ns3/core-module.h"
#include "ns3/network-module.h"
#include "ns3/internet-module.h"
#include "ns3/point-to-point-module.h"
#include "ns3/csma-module.h"
#include "ns3/applications-module.h"
#include "ns3/flow-monitor-module.h"
#include "ns3/netanim-module.h"
#include "ns3/mobility-module.h"

using namespace ns3;

NS_LOG_COMPONENT_DEFINE("AIBasedNetworkAnalyzer");

// ---------------- GLOBAL CONFIGURATION ----------------

double g_stopTime = 10.0;
uint32_t g_packetSize = 1024;
uint32_t g_maxPackets = 10000;
double g_interval = 0.001;

double throughputWeight = 10.0;
double delayWeight = 2.0;
double packetLossWeight = 50.0;

// ---------------- DATA STRUCTURE ----------------

struct Metrics
{
    std::string topology;

    double throughput;
    double delay;
    double packetLoss;
    double score;

    uint64_t txPackets;
    uint64_t rxPackets;
};

// ---------------- SCORE CALCULATION ----------------

void CalculateScore(Metrics &m)
{
    m.score =
        (m.throughput * throughputWeight) -
        (m.delay * delayWeight) -
        (m.packetLoss * packetLossWeight);
}

// ---------------- METRICS PARSER ----------------

Metrics ParseMetrics(Ptr<FlowMonitor> monitor,
                     FlowMonitorHelper &flowHelper,
                     std::string name)
{
    monitor->CheckForLostPackets();

    Ptr<Ipv4FlowClassifier> classifier =
        DynamicCast<Ipv4FlowClassifier>(
            flowHelper.GetClassifier());

    std::map<FlowId, FlowMonitor::FlowStats> stats =
        monitor->GetFlowStats();

    uint64_t totalRxBytes = 0;
    uint64_t totalTxPackets = 0;
    uint64_t totalRxPackets = 0;

    double totalDelay = 0;

    for (auto const &flow : stats)
    {
        Ipv4FlowClassifier::FiveTuple t =
            classifier->FindFlow(flow.first);

        if (t.destinationPort == 9)
        {
            totalRxBytes += flow.second.rxBytes;

            totalTxPackets += flow.second.txPackets;
            totalRxPackets += flow.second.rxPackets;

            totalDelay +=
                flow.second.delaySum.GetSeconds();
        }
    }

    Metrics m;

    m.topology = name;

    m.txPackets = totalTxPackets;
    m.rxPackets = totalRxPackets;

    double activeTime = g_stopTime - 1.0;

    m.throughput =
        (totalRxBytes * 8.0) /
        (activeTime * 1000000.0);

    m.delay =
        (totalRxPackets > 0)
            ? (totalDelay / totalRxPackets) * 1000
            : 0;

    m.packetLoss =
        (totalTxPackets > 0)
            ? ((totalTxPackets - totalRxPackets) /
               (double)totalTxPackets) *
                  100
            : 0;

    CalculateScore(m);

    return m;
}

// ---------------- POINT TO POINT ----------------

Metrics RunPointToPoint()
{
    std::cout << "\nRunning Point-to-Point...\n";

    NodeContainer nodes;
    nodes.Create(5);

    InternetStackHelper stack;
    stack.Install(nodes);

    MobilityHelper mobility;
    mobility.SetMobilityModel(
        "ns3::ConstantPositionMobilityModel");

    mobility.Install(nodes);

    PointToPointHelper p2p;

    p2p.SetDeviceAttribute(
        "DataRate",
        StringValue("10Mbps"));

    p2p.SetChannelAttribute(
        "Delay",
        StringValue("2ms"));

    Ipv4AddressHelper address;

    Ipv4InterfaceContainer targetInterfaces;

    for (uint32_t i = 0; i < 4; i++)
    {
        NodeContainer pair(
            nodes.Get(i),
            nodes.Get(i + 1));

        NetDeviceContainer devices =
            p2p.Install(pair);

        std::ostringstream subnet;

        subnet << "10.1." << i + 1 << ".0";

        address.SetBase(
            subnet.str().c_str(),
            "255.255.255.0");

        Ipv4InterfaceContainer interfaces =
            address.Assign(devices);

        if (i == 3)
        {
            targetInterfaces = interfaces;
        }
    }

    Ipv4GlobalRoutingHelper::PopulateRoutingTables();

    uint16_t port = 9;

    PacketSinkHelper sink(
        "ns3::UdpSocketFactory",
        InetSocketAddress(
            Ipv4Address::GetAny(),
            port));

    ApplicationContainer server =
        sink.Install(nodes.Get(4));

    server.Start(Seconds(0.5));
    server.Stop(Seconds(g_stopTime));

    Ipv4Address destination =
        targetInterfaces.GetAddress(1);

    UdpClientHelper client(destination, port);

    client.SetAttribute(
        "MaxPackets",
        UintegerValue(g_maxPackets));

    client.SetAttribute(
        "Interval",
        TimeValue(Seconds(g_interval)));

    client.SetAttribute(
        "PacketSize",
        UintegerValue(g_packetSize));

    ApplicationContainer c1 =
        client.Install(nodes.Get(0));

    c1.Start(Seconds(1.0));
    c1.Stop(Seconds(g_stopTime));

    ApplicationContainer c2 =
        client.Install(nodes.Get(1));

    c2.Start(Seconds(1.1));
    c2.Stop(Seconds(g_stopTime));

    AnimationInterface anim("p2p.xml");

    for (uint32_t i = 0; i < 5; i++)
    {
        anim.SetConstantPosition(
            nodes.Get(i),
            20 * i,
            50);
    }

    FlowMonitorHelper flowHelper;

    Ptr<FlowMonitor> monitor =
        flowHelper.InstallAll();

    Simulator::Stop(Seconds(g_stopTime));

    Simulator::Run();

    Metrics result =
        ParseMetrics(
            monitor,
            flowHelper,
            "PointToPoint");

    Simulator::Destroy();

    return result;
}

// ---------------- BUS TOPOLOGY ----------------

Metrics RunBus()
{
    std::cout << "\nRunning Bus Topology...\n";

    NodeContainer nodes;
    nodes.Create(5);

    InternetStackHelper stack;
    stack.Install(nodes);

    CsmaHelper csma;

    csma.SetChannelAttribute(
        "DataRate",
        StringValue("10Mbps"));

    csma.SetChannelAttribute(
        "Delay",
        TimeValue(NanoSeconds(6560)));

    NetDeviceContainer devices =
        csma.Install(nodes);

    Ipv4AddressHelper address;

    address.SetBase(
        "10.2.1.0",
        "255.255.255.0");

    Ipv4InterfaceContainer interfaces =
        address.Assign(devices);

    Ipv4GlobalRoutingHelper::PopulateRoutingTables();

    uint16_t port = 9;

    PacketSinkHelper sink(
        "ns3::UdpSocketFactory",
        InetSocketAddress(
            Ipv4Address::GetAny(),
            port));

    ApplicationContainer server =
        sink.Install(nodes.Get(4));

    server.Start(Seconds(0.5));
    server.Stop(Seconds(g_stopTime));

    UdpClientHelper client(
        interfaces.GetAddress(4),
        port);

    client.SetAttribute(
        "MaxPackets",
        UintegerValue(g_maxPackets));

    client.SetAttribute(
        "Interval",
        TimeValue(Seconds(g_interval)));

    client.SetAttribute(
        "PacketSize",
        UintegerValue(g_packetSize));

    ApplicationContainer c1 =
        client.Install(nodes.Get(0));

    c1.Start(Seconds(1.0));
    c1.Stop(Seconds(g_stopTime));

    ApplicationContainer c2 =
        client.Install(nodes.Get(1));

    c2.Start(Seconds(1.1));
    c2.Stop(Seconds(g_stopTime));

    AnimationInterface anim("bus.xml");

    for (uint32_t i = 0; i < 5; i++)
    {
        anim.SetConstantPosition(
            nodes.Get(i),
            20 * i,
            50);
    }

    FlowMonitorHelper flowHelper;

    Ptr<FlowMonitor> monitor =
        flowHelper.InstallAll();

    Simulator::Stop(Seconds(g_stopTime));

    Simulator::Run();

    Metrics result =
        ParseMetrics(
            monitor,
            flowHelper,
            "Bus");

    Simulator::Destroy();

    return result;
}

// ---------------- STAR TOPOLOGY ----------------

Metrics RunStar()
{
    std::cout << "\nRunning Star Topology...\n";

    NodeContainer hub;
    hub.Create(1);

    NodeContainer spokes;
    spokes.Create(4);

    InternetStackHelper stack;

    stack.Install(hub);
    stack.Install(spokes);

    PointToPointHelper p2p;

    p2p.SetDeviceAttribute(
        "DataRate",
        StringValue("10Mbps"));

    p2p.SetChannelAttribute(
        "Delay",
        StringValue("2ms"));

    Ipv4AddressHelper address;

    Ipv4InterfaceContainer targetInterfaces;

    for (uint32_t i = 0; i < 4; i++)
    {
        NodeContainer pair(
            hub.Get(0),
            spokes.Get(i));

        NetDeviceContainer devices =
            p2p.Install(pair);

        std::ostringstream subnet;

        subnet << "10.3." << i + 1 << ".0";

        address.SetBase(
            subnet.str().c_str(),
            "255.255.255.0");

        Ipv4InterfaceContainer interfaces =
            address.Assign(devices);

        if (i == 3)
        {
            targetInterfaces = interfaces;
        }
    }

    Ipv4GlobalRoutingHelper::PopulateRoutingTables();

    uint16_t port = 9;

    PacketSinkHelper sink(
        "ns3::UdpSocketFactory",
        InetSocketAddress(
            Ipv4Address::GetAny(),
            port));

    ApplicationContainer server =
        sink.Install(spokes.Get(3));

    server.Start(Seconds(0.5));
    server.Stop(Seconds(g_stopTime));

    UdpClientHelper client(
        targetInterfaces.GetAddress(1),
        port);

    client.SetAttribute(
        "MaxPackets",
        UintegerValue(g_maxPackets));

    client.SetAttribute(
        "Interval",
        TimeValue(Seconds(g_interval)));

    client.SetAttribute(
        "PacketSize",
        UintegerValue(g_packetSize));

    ApplicationContainer c1 =
        client.Install(spokes.Get(0));

    c1.Start(Seconds(1.0));
    c1.Stop(Seconds(g_stopTime));

    ApplicationContainer c2 =
        client.Install(spokes.Get(1));

    c2.Start(Seconds(1.1));
    c2.Stop(Seconds(g_stopTime));

    AnimationInterface anim("star.xml");

    anim.SetConstantPosition(hub.Get(0), 50, 50);

    anim.SetConstantPosition(spokes.Get(0), 50, 20);
    anim.SetConstantPosition(spokes.Get(1), 80, 50);
    anim.SetConstantPosition(spokes.Get(2), 50, 80);
    anim.SetConstantPosition(spokes.Get(3), 20, 50);

    FlowMonitorHelper flowHelper;

    Ptr<FlowMonitor> monitor =
        flowHelper.InstallAll();

    Simulator::Stop(Seconds(g_stopTime));

    Simulator::Run();

    Metrics result =
        ParseMetrics(
            monitor,
            flowHelper,
            "Star");

    Simulator::Destroy();

    return result;
}

// ---------------- RESULTS ----------------

void PrintResults(std::vector<Metrics> &results)
{
    std::cout << "\n\n===== FINAL RESULTS =====\n\n";

    std::cout
        << std::left
        << std::setw(20) << "Topology"
        << std::setw(15) << "Throughput"
        << std::setw(15) << "Delay"
        << std::setw(15) << "Loss"
        << std::setw(15) << "Score"
        << "\n";

    Metrics best = results[0];

    for (auto &r : results)
    {
        if (r.score > best.score)
        {
            best = r;
        }

        std::cout
            << std::setw(20) << r.topology
            << std::setw(15) << r.throughput
            << std::setw(15) << r.delay
            << std::setw(15) << r.packetLoss
            << std::setw(15) << r.score
            << "\n";
    }

    std::cout << "\nBEST TOPOLOGY: "
              << best.topology
              << "\n";

    std::ofstream out("results.txt");

    for (auto &r : results)
    {
        out
            << r.topology
            << " "
            << r.throughput
            << " "
            << r.delay
            << " "
            << r.packetLoss
            << " "
            << r.score
            << "\n";
    }

    out.close();
}

// ---------------- MAIN FUNCTION ----------------

int main(int argc, char *argv[])
{
    Time::SetResolution(NanoSeconds(1));

    std::vector<Metrics> results;

    results.push_back(RunPointToPoint());

    results.push_back(RunBus());

    results.push_back(RunStar());

    PrintResults(results);

    return 0;
}
