#!/bin/bash
set -e

NODES=(1 2 3)

case "$1" in
  start)
    # 1. Pure L2 virtual switch (no IP on host = completely air-gapped from host stack)
    ip link add br-lan type bridge
    # Disable multicast snooping so ff02::1 / Neighbor Discovery works reliably without a router
    ip link set br-lan type bridge mcast_snooping 0
    ip link set br-lan up

    for i in "${NODES[@]}"; do
      NS="ns-node${i}"
      VETH_HOST="veth-br-${i}"
      VETH_TMP="veth-tmp-${i}"

      ip netns add "$NS"
      ip link add "$VETH_HOST" type veth peer name "$VETH_TMP"

      # Plug host side into the virtual switch
      ip link set "$VETH_HOST" master br-lan
      ip link set "$VETH_HOST" up

      # Move peer into namespace and rename to uniform 'eth0'
      ip link set "$VETH_TMP" netns "$NS"
      ip netns exec "$NS" ip link set dev "$VETH_TMP" name eth0

      # Bring up loopback and configure static fe80:: link-local on eth0
      ip netns exec "$NS" ip link set lo up
      ip netns exec "$NS" ip link set dev eth0 addrgenmode none
      ip netns exec "$NS" ip -6 addr add "fe80::${i}/64" dev eth0
      ip netns exec "$NS" ip link set eth0 up
    done
    ;;
  stop)
    for i in "${NODES[@]}"; do
      ip netns delete "ns-node${i}" 2>/dev/null || true
      ip link delete "veth-br-${i}" 2>/dev/null || true
    done
    ip link delete br-lan 2>/dev/null || true
    ;;
esac

# launch with sudo ip netns exec ns-node<NodeNo> sudo -u "$USER" build/KlenaloServer