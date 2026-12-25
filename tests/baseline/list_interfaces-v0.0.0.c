/*
 * Copyright (c) 2024-2026 p4rol
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */
/**
 * This program enumerates the system's network interfaces on OpenBSD-like systems and
 * gathers relevant information about each interface: MAC address, IPv4 address, netmask,
 * network size, link speed, status, and interface type. It also detects if an interface is
 * a VLAN or PPPoE and, if so, determines its "parent" interface. Finally, it sorts the
 * interfaces in a way that groups child and parent interfaces together and prints all
 * information in a table.
 *
 * Major steps:
 * 1) Use getifaddrs() to gather interface names and addresses.
 * 2) For each interface, collect:
 *    - MAC address (AF_LINK)
 *    - IPv4 address, netmask, and (derived) network size (AF_INET)
 *    - Link speed (via SIOCGIFMEDIA if possible)
 *    - Status (UP or DOWN)
 *    - Interface type (Ethernet, VLAN, PPPoE, etc.)
 * 3) If an interface is VLAN or PPPoE, find its parent interface (via SIOCGETVLAN or
 *    by parsing ifconfig output for PPPoE).
 * 4) Mark which interfaces are in a parent-child chain.
 * 5) Sort interfaces in a way that ensures child-parent relationships appear close.
 * 6) Print a table of all interfaces with aligned columns.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>     // for tolower(), isspace()
#include <unistd.h>
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <errno.h>
#include <limits.h>

#include <net/if_dl.h>
#include <netinet/in.h>
#include <net/if_media.h>
#include <net/if_types.h>  
#include <net/if_vlan_var.h>  // For SIOCGETVLAN, struct vlanreq

/**
 * A struct storing all info about one interface.
 */
typedef struct InterfaceInfo {
    char *iface;             // Interface name, e.g. "em0"
    char *mac_str;           // MAC address as a string (or parent's name if VLAN/PPPoE child)
    char *ip_str;            // First IPv4 address found (otherwise "N/A" if none)
    char *netmask_str;       // CIDR notation, e.g. "/24"
    char *network_size_str;  // Number of possible hosts in the network portion, e.g. "256"
    char *speed_str;         // Link speed, e.g. "1000 Mbps"
    char *status_str;        // Interface status "up" or "down"
    char *type_str;          // A label for the type (Ethernet, VLAN, PPPoE, etc.)

    struct InterfaceInfo *parent;  // For VLAN or PPPoE, a pointer to the real/parent interface
    int is_pppoe_or_vlan;          // Flag to mark if this interface is a PPPoE or VLAN interface
    int in_chain;                  // Flag to mark if this interface is part of a child->parent chain
} InterfaceInfo;

/**
 * Return pointer to an existing InterfaceInfo if we already have one with the name `name`,
 * otherwise returns NULL.
 *
 * list  - array of InterfaceInfo pointers
 * count - how many items are in 'list'
 * name  - the interface name to look for
 */
static InterfaceInfo* find_interface_info_by_name(InterfaceInfo** list, int count, const char* name)
{
    for(int i = 0; i < count; i++){
        if(list[i] && strcmp(list[i]->iface, name) == 0){
            return list[i];
        }
    }
    return NULL;
}

/**
 * For VLAN interfaces: use the SIOCGETVLAN ioctl to retrieve the real
 * parent interface name (e.g., "em0" for "vlan10").
 *
 * iface         - The VLAN interface name (e.g. "vlan10")
 * out_parent    - Where to store the resulting parent interface name
 * parent_size   - The size of out_parent buffer
 *
 * Returns 0 on success, or -1 on error/parent not found.
 */
int get_vlan_parent(const char* iface, char* out_parent, size_t parent_size)
{
    struct vlanreq vreq;
    struct ifreq ifr;
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if(fd < 0){
        // Socket creation error or not supported
        return -1;
    }
    memset(&vreq, 0, sizeof(vreq));
    memset(&ifr, 0, sizeof(ifr));

    strncpy(ifr.ifr_name, iface, IFNAMSIZ-1);   // Set the interface name
    ifr.ifr_data = (caddr_t)&vreq;             // Attach the vlanreq struct to ifr

    // Attempt to get VLAN configuration
    if(ioctl(fd, SIOCGETVLAN, &ifr) < 0){
        close(fd);
        return -1; 
    }
    close(fd);

    // If there's no parent name stored, it's not considered a valid VLAN
    if(vreq.vlr_parent[0] == '\0') return -1;

    snprintf(out_parent, parent_size, "%s", vreq.vlr_parent);
    return 0;
}

/**
 * For PPPoE interfaces: fallback method to parse `ifconfig pppoeX` output
 * looking for a line containing "dev: <parent>" to figure out the parent interface.
 *
 * iface       - The PPPoE interface name (e.g. "pppoe0")
 * out_parent  - Where to store the resulting parent interface name
 * parent_size - The size of out_parent buffer
 *
 * Returns 0 on success, or -1 if not found.
 *
 * This function calls popen("ifconfig ...") and reads the output line by line,
 * searching for a line that contains "dev:" (case-insensitive). It then extracts
 * the text after "dev:" as the parent interface.
 */
int get_pppoe_parent_by_ifconfig(const char *iface, char *out_parent, size_t parent_size)
{
    if (!iface || !out_parent) return -1;
    out_parent[0] = '\0';

    char cmd[256];
    snprintf(cmd, sizeof(cmd), "ifconfig %s 2>/dev/null", iface);

    FILE *fp = popen(cmd, "r");
    if (!fp) return -1;

    char line[512];
    while (fgets(line, sizeof(line), fp)) {
        // Make a lowercase copy for easier case-insensitive searching
        char lower[512];
        strncpy(lower, line, sizeof(lower));
        for (char *p = lower; *p; p++) {
            *p = (char)tolower((unsigned char)*p);
        }
        // Look for "dev:" in the lowered line
        char *p = strstr(lower, "dev:");
        if (p) {
            // Find how far into the line "dev:" was found
            int offset = (int)(p - lower);
            // Use the same offset in the original line to preserve original characters/spaces
            char *orig = line + offset;
            orig += 4;  // skip the substring "dev:"

            // Skip any whitespace after "dev:"
            while (isspace((unsigned char)*orig)) {
                orig++;
            }

            // Copy out the potential parent interface name until whitespace or buffer limit
            char parent[IFNAMSIZ];
            int i = 0;
            while (*orig && !isspace((unsigned char)*orig) && i < IFNAMSIZ - 1) {
                parent[i++] = *orig++;
            }
            parent[i] = '\0';

            snprintf(out_parent, parent_size, "%s", parent);
            break;
        }
    }
    pclose(fp);
    return (out_parent[0] == '\0') ? -1 : 0;
}

/**
 * Retrieve the MAC address (in the form "xx:xx:xx:xx:xx:xx") for a given interface.
 *
 * iface    - interface name, e.g. "em0"
 * mac_str  - buffer to store result, must be at least 18 bytes
 *
 * Returns 0 on success, or -1 on failure (e.g. no hardware address found).
 */
int get_mac_address(const char *iface, char *mac_str)
{
    struct ifaddrs *ifaddr, *ifa;
    if (getifaddrs(&ifaddr) == -1) {
        return -1;
    }

    int rc = -1;
    for (ifa = ifaddr; ifa; ifa = ifa->ifa_next) {
        // We only care about AF_LINK family addresses for MAC
        if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_LINK) continue;

        // Match the interface name
        if (strcmp(ifa->ifa_name, iface) == 0) {
            // Convert the link-level address into a readable MAC string
            struct sockaddr_dl *sdl = (struct sockaddr_dl *)ifa->ifa_addr;
            unsigned char *mac = (unsigned char *)LLADDR(sdl);
            sprintf(mac_str, "%02x:%02x:%02x:%02x:%02x:%02x",
                    mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
            rc = 0;
            break;
        }
    }
    freeifaddrs(ifaddr);
    return rc;
}

/**
 * Attempt to retrieve the link speed (e.g. "1000 Mbps") for a given interface using
 * the SIOCGIFMEDIA ioctl. This currently focuses on basic Ethernet speeds.
 *
 * iface   - interface name, e.g. "em0"
 * speed_str  - buffer to store the speed string
 * size        - size of the speed_str buffer
 *
 * Returns 0 on success, or -1 on error.
 * If an error occurs or the interface doesn't appear to be recognized, speed_str will be "-".
 */
int get_link_speed(const char *iface, char *speed_str, size_t size)
{
    struct ifmediareq ifmr;
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) {
        snprintf(speed_str, size, "-");
        return -1;
    }

    memset(&ifmr, 0, sizeof(ifmr));
    strncpy(ifmr.ifm_name, iface, sizeof(ifmr.ifm_name) - 1);

    // SIOCGIFMEDIA retrieves the current media configuration and status
    if (ioctl(fd, SIOCGIFMEDIA, &ifmr) < 0) {
        close(fd);
        snprintf(speed_str, size, "-");
        return 0;
    }
    close(fd);

    // Try to decode the speed if it's Ethernet
    if ((ifmr.ifm_current & IFM_ETHER) == IFM_ETHER) {
        int sub = IFM_SUBTYPE(ifmr.ifm_active);
        switch (sub) {
            case IFM_10_T:   
            case IFM_10_STP:   
            case IFM_10_2:
                snprintf(speed_str, size, "10 Mbps");
                break;
            case IFM_100_TX: 
            case IFM_100_FX:   
            case IFM_100_T4:
            case IFM_100_VG:
                snprintf(speed_str, size, "100 Mbps");
                break;
            case IFM_1000_T: 
            case IFM_1000_SX:  
            case IFM_1000_LX:
            case IFM_1000_CX:
                snprintf(speed_str, size, "1000 Mbps");
                break;
            default:
                snprintf(speed_str, size, "-");
                break;
        }
    } else {
        snprintf(speed_str, size, "-");
    }
    return 0;
}

/**
 * A simple heuristic to guess if the given interface name likely corresponds to a
 * hardware Ethernet interface, by checking if it starts with known driver prefixes
 * (like "em", "igc", "re", etc.).
 *
 * This is just a heuristic for labeling.
 */
int is_ethernet_interface(const char *iface)
{
    const char* drivers[] = {
        "em","igc","re","rge","xl","xe","axen","enc","pflog"
    };
    int n = (int)(sizeof(drivers)/sizeof(drivers[0]));
    for(int i = 0; i < n; i++){
        if(strncmp(iface, drivers[i], strlen(drivers[i])) == 0){
            return 1;
        }
    }
    return 0;
}

/**
 * Checks if `candidateParentName` is in the parent chain of `child`. This function
 * walks up from `child->parent`, then `child->parent->parent`, etc., looking for
 * an interface whose name matches `candidateParentName`.
 *
 * child              - the starting interface
 * candidateParentName - the interface name we want to see if is in the chain
 *
 * Returns 1 if found, otherwise 0.
 */
static int is_in_parent_chain(const InterfaceInfo *child, const char *candidateParentName)
{
    while (child && child->parent) {
        if (strcmp(child->parent->iface, candidateParentName) == 0) {
            return 1;
        }
        child = child->parent;
    }
    return 0;
}

/**
 * Custom comparator for sorting an array of InterfaceInfo pointers. We want
 * child->parent relationships to appear adjacent, with the child listed first.
 *
 * The rules for sorting are:
 * 1) If exactly one interface is part of a chain, list that one first.
 * 2) If both are in chains:
 *    - If one is the child of the other, the child is listed first.
 *    - If unrelated, fall back to alphabetical ordering by interface name.
 * 3) If neither is in a chain, sort alphabetically by interface name.
 */
int compare_interfaces(const void *a, const void *b)
{
    const InterfaceInfo *ia = *(const InterfaceInfo **)a;
    const InterfaceInfo *ib = *(const InterfaceInfo **)b;

    // Check chain membership first
    if (ia->in_chain && !ib->in_chain) {
        return -1; // ia < ib, so ia goes first
    } 
    if (!ia->in_chain && ib->in_chain) {
        return 1;  // ia > ib, so ib goes first
    }

    // If both are in chains, see if one is in the parent chain of the other
    if (ia->in_chain && ib->in_chain) {
        if (is_in_parent_chain(ia, ib->iface)) {
            // ia is child, ib is parent => child should come first
            return -1;
        }
        if (is_in_parent_chain(ib, ia->iface)) {
            // ib is child, ia is parent => child should come first
            return 1;
        }
        // Otherwise, neither is parent of the other => alphabetical fallback
    }

    // If both are out of chain or we've exhausted chain checks, compare names
    return strcmp(ia->iface, ib->iface);
}

int main(void)
{
    struct ifaddrs *ifaddr = NULL;
    if (getifaddrs(&ifaddr) == -1) {
        perror("getifaddrs");
        return 1;
    }

    // We'll store pointers to InterfaceInfo in a dynamically expandable array.
    int if_count = 0, if_capacity = 16;
    InterfaceInfo** list = malloc(if_capacity * sizeof(InterfaceInfo*));
    if (!list) {
        fprintf(stderr,"malloc failed\n");
        return 1;
    }
    memset(list, 0, if_capacity * sizeof(InterfaceInfo*));

    // We'll also track interface names we've processed to avoid duplicates,
    // because getifaddrs can return multiple records for the same interface
    // (for each address family, for example).
    char** processed = malloc(if_capacity * sizeof(char*));
    int processed_count = 0;
    if (!processed) {
        fprintf(stderr,"malloc failed\n");
        return 1;
    }

    // 1) Collect "real" interfaces from getifaddrs by iterating all returned ifaddrs
    //    and capturing the first AF_INET address for each.
    for (struct ifaddrs* ifa = ifaddr; ifa; ifa = ifa->ifa_next) {
        if (!ifa->ifa_name) continue;

        // Check if we've already added this interface name
        int skip = 0;
        for (int i=0; i < processed_count; i++){
            if (strcmp(ifa->ifa_name, processed[i]) == 0){
                skip = 1;
                break;
            }
        }
        if (skip) continue;

        // If needed, expand the capacity of our arrays
        if (if_count >= if_capacity) {
            if_capacity *= 2;
            list = realloc(list, if_capacity*sizeof(InterfaceInfo*));
            processed = realloc(processed, if_capacity*sizeof(char*));
            if(!list || !processed){
                fprintf(stderr,"realloc failed\n");
                return 1;
            }
        }

        // Mark this interface name as processed
        processed[processed_count] = strdup(ifa->ifa_name);
        processed_count++;

        // We'll look for the first AF_INET address for this interface
        // (some interfaces might not have any AF_INET addresses)
        char* ip_val = "N/A";
        char* nm_val = "N/A";
        char* nw_val = "N/A";

        // We'll walk forward through the ifaddrs list from 'ifa' to see if the same
        // interface name has an AF_INET record. If found, store it and break.
        struct ifaddrs *cur = ifa;
        while(cur && strcmp(cur->ifa_name, ifa->ifa_name) == 0){
            if(cur->ifa_addr && cur->ifa_addr->sa_family == AF_INET){
                static char ip_str[INET_ADDRSTRLEN];
                static char netm_str[8];
                static char nw_str[20];

                struct sockaddr_in* addr = (struct sockaddr_in*)cur->ifa_addr;
                struct sockaddr_in* mask = (struct sockaddr_in*)cur->ifa_netmask;

                // Convert IP address to string
                inet_ntop(AF_INET, &addr->sin_addr, ip_str, INET_ADDRSTRLEN);
                ip_val = ip_str;

                // If a netmask is present, attempt to convert it to CIDR notation
                // and also compute the total number of possible hosts.
                if (mask) {
                    unsigned long val = ntohl(mask->sin_addr.s_addr);
                    int cidr = 0;
                    // Count how many bits at the start are set (1)
                    while(val & 0x80000000) {
                        cidr++;
                        val <<= 1;
                    }
                    snprintf(netm_str, sizeof(netm_str), "/%d", cidr);
                    nm_val = netm_str;

                    // e.g., for /24, we have 2^(32-24) = 256 addresses
                    unsigned int total = (1 << (32 - cidr));
                    snprintf(nw_str, sizeof(nw_str), "%u", total);
                    nw_val = nw_str;
                }
                break; // we only record the first AF_INET address
            }
            cur = cur->ifa_next;
        }

        // Retrieve the MAC (AF_LINK) address
        char mac_buf[18] = "N/A";
        if (get_mac_address(ifa->ifa_name, mac_buf) == -1){
            snprintf(mac_buf, sizeof(mac_buf), "N/A");
        }
        // If we see "00:00:00:00:00:00", treat that as nonexistent
        if (strcmp(mac_buf, "00:00:00:00:00:00") == 0){
            snprintf(mac_buf, sizeof(mac_buf), "-");
        }

        // Retrieve link speed
        char speed_buf[32] = "-";
        if (get_link_speed(ifa->ifa_name, speed_buf, sizeof(speed_buf)) == -1){
            snprintf(speed_buf, sizeof(speed_buf), "-");
        }

        // Determine if interface is up or down
        const char* status = (ifa->ifa_flags & IFF_UP) ? "up" : "down";

        // Make a guess at interface type (Ethernet, VLAN, PPPoE, etc.)
        char* type;
        if (strcmp(ifa->ifa_name, "lo0") == 0) {
            type = "Loopback";
        } else if (strncmp(ifa->ifa_name, "vlan", 4) == 0) {
            type = "VLAN";
        } else if (strncmp(ifa->ifa_name, "pppoe", 5) == 0) {
            type = "PPPoE";
        } else if (strncmp(ifa->ifa_name, "pflog", 5) == 0) {
            type = "pflog";
        } else if (strncmp(ifa->ifa_name, "enc", 3) == 0) {
            type = "enc";
        } else if (is_ethernet_interface(ifa->ifa_name)) {
            type = "Ethernet";
        } else {
            type = "Other";
        }

        // Allocate an InterfaceInfo struct and populate it
        InterfaceInfo *inf = calloc(1, sizeof(InterfaceInfo));
        inf->iface = strdup(ifa->ifa_name);
        inf->mac_str = strdup(mac_buf);
        inf->ip_str  = strdup(ip_val);
        inf->netmask_str = strdup(nm_val);
        inf->network_size_str = strdup(nw_val);
        inf->speed_str = strdup(speed_buf);
        inf->status_str = strdup(status);
        inf->type_str = strdup(type);
        inf->parent = NULL;
        inf->is_pppoe_or_vlan = 0;
        inf->in_chain = 0;

        // For VLAN interfaces, override link speed with "-"
        if (strcmp(type, "VLAN") == 0) {
            snprintf(inf->speed_str, sizeof(inf->speed_str), "-");
        }

        list[if_count] = inf;
        if_count++;
    }

    // 2) Now that we have a list of interfaces, let's figure out parent interfaces
    //    for VLAN and PPPoE if applicable.
    for (int i = 0; i < if_count; i++) {
        InterfaceInfo* inf = list[i];
        // If it's VLAN, get parent name via SIOCGETVLAN
        if (strncmp(inf->iface, "vlan", 4) == 0) {
            char parent_iface[IFNAMSIZ];
            parent_iface[0] = '\0';
            if (get_vlan_parent(inf->iface, parent_iface, sizeof(parent_iface)) == 0) {
                // See if the parent is already in our list
                InterfaceInfo* parent = find_interface_info_by_name(list, if_count, parent_iface);
                if (parent) {
                    inf->parent = parent;
                } else {
                    // If the parent doesn't exist in our list, create a minimal "dummy" entry for it
                    InterfaceInfo* p = calloc(1, sizeof(InterfaceInfo));
                    p->iface = strdup(parent_iface);

                    // Attempt to get the parent's MAC address
                    char mac_buf[18];
                    if(get_mac_address(parent_iface, mac_buf) == -1){
                        snprintf(mac_buf, sizeof(mac_buf), "N/A");
                    }
                    inf->mac_str = strdup(mac_buf);
                    p->mac_str   = inf->mac_str; // Note: reusing the same string reference
                    inf->parent  = p;

                    // Insert new parent into the list
                    if (if_count >= if_capacity) {
                        if_capacity *= 2;
                        list = realloc(list, if_capacity * sizeof(InterfaceInfo*));
                    }
                    list[if_count++] = p;
                }
                inf->is_pppoe_or_vlan = 1;
            }
        }
        // If it's PPPoE, try to parse parent from `ifconfig` output
        else if(strncmp(inf->iface, "pppoe", 5) == 0) {
            char parent_iface[IFNAMSIZ];
            parent_iface[0] = '\0';
            if (get_pppoe_parent_by_ifconfig(inf->iface, parent_iface, sizeof(parent_iface)) == 0) {
                InterfaceInfo* parent = find_interface_info_by_name(list, if_count, parent_iface);
                if (parent) {
                    inf->parent = parent;
                } else {
                    // Create dummy if not found
                    InterfaceInfo* p = calloc(1, sizeof(InterfaceInfo));
                    p->iface = strdup(parent_iface);

                    char mac_buf[18];
                    if(get_mac_address(parent_iface, mac_buf) == -1){
                        snprintf(mac_buf, sizeof(mac_buf), "N/A");
                    }
                    inf->mac_str = strdup(mac_buf);
                    p->mac_str   = inf->mac_str;
                    inf->parent  = p;

                    if(if_count >= if_capacity) {
                        if_capacity *= 2;
                        list = realloc(list, if_capacity*sizeof(InterfaceInfo*));
                    }
                    list[if_count++] = p;
                }
                inf->is_pppoe_or_vlan = 1;
            }
        }
    }

    // 3) Mark 'in_chain' if an interface is a child or parent in any child->parent relationship
    //    We do this by a simple pass: if an interface has a parent, then both child and parent
    //    are set in_chain = 1.
    for (int i = 0; i < if_count; i++) {
        InterfaceInfo* c = list[i];
        if (c->parent) {
            c->in_chain = 1;
            c->parent->in_chain = 1;
        }
    }

    // 4) Sort interfaces with our custom comparator so that children appear before their parents
    //    where possible, and otherwise alphabetically.
    qsort(list, if_count, sizeof(InterfaceInfo*), compare_interfaces);

    // We'll measure the width of each column so that the table can be printed neatly.
    int max_iface_len = 0, max_mac_len = 0, max_ip_len = 0;
    int max_nm_len = 0, max_nw_len = 0, max_sp_len = 0;
    int max_st_len = 0, max_ty_len = 0;

    // Determine maximum widths of each column
    for(int i = 0; i < if_count; i++){
        if(!list[i]) continue;
        InterfaceInfo* inf = list[i];
        int lif = (int)strlen(inf->iface);
        int lmac = (int)strlen(inf->mac_str);
        int lip = (int)strlen(inf->ip_str);
        int lnm = (int)strlen(inf->netmask_str);
        int lnw = (int)strlen(inf->network_size_str);
        int lsp = (int)strlen(inf->speed_str);
        int lst = (int)strlen(inf->status_str);
        int lty = (int)strlen(inf->type_str);

        if(lif > max_iface_len) max_iface_len = lif;
        if(lmac > max_mac_len)  max_mac_len = lmac;
        if(lip > max_ip_len)    max_ip_len = lip;
        if(lnm > max_nm_len)    max_nm_len = lnm;
        if(lnw > max_nw_len)    max_nw_len = lnw;
        if(lsp > max_sp_len)    max_sp_len = lsp;
        if(lst > max_st_len)    max_st_len = lst;
        if(lty > max_ty_len)    max_ty_len = lty;
    }

    // Compare with the header names to ensure columns are wide enough for headers
    {
        #define MMAX(a,b) if((b)>(a))(a)=(b)
        int hi  = (int)strlen("Interface");
        int hm  = (int)strlen("MAC-Address");
        int hi4 = (int)strlen("IPv4-Address");
        int hnm = (int)strlen("Netmask");
        int hnw = (int)strlen("Network-Size");
        int hsp = (int)strlen("Link-Speed");
        int hst = (int)strlen("Status");
        int hty = (int)strlen("Type");

        MMAX(max_iface_len, hi);
        MMAX(max_mac_len,   hm);
        MMAX(max_ip_len,    hi4);
        MMAX(max_nm_len,    hnm);
        MMAX(max_nw_len,    hnw);
        MMAX(max_sp_len,    hsp);
        MMAX(max_st_len,    hst);
        MMAX(max_ty_len,    hty);
    }

    // Print the table header
    printf("%-*s %-*s %-*s %-*s %-*s %-*s %-*s %-*s\n",
        max_iface_len, "Interface",
        max_mac_len,   "MAC-Address",
        max_ip_len,    "IPv4-Address",
        max_nm_len,    "Netmask",
        max_nw_len,    "Network-Size",
        max_sp_len,    "Link-Speed",
        max_st_len,    "Status",
        max_ty_len,    "Type"
    );

    // Print an underline beneath the header
    #define PRINT_DASHES(n) \
        do { for(int _i = 0; _i < (n); _i++) putchar('-'); } while(0)

    PRINT_DASHES(max_iface_len); putchar(' ');
    PRINT_DASHES(max_mac_len);   putchar(' ');
    PRINT_DASHES(max_ip_len);    putchar(' ');
    PRINT_DASHES(max_nm_len);    putchar(' ');
    PRINT_DASHES(max_nw_len);    putchar(' ');
    PRINT_DASHES(max_sp_len);    putchar(' ');
    PRINT_DASHES(max_st_len);    putchar(' ');
    PRINT_DASHES(max_ty_len);    putchar('\n');

    // Print each interface row
    for(int i = 0; i < if_count; i++){
        InterfaceInfo* inf = list[i];
        if (!inf) continue;

        // Convert "N/A" to "-" for printing
        #define FIX_NA(src, dst) \
          do { if(strcmp((src), "N/A") == 0) snprintf((dst), sizeof(dst), "-"); \
               else snprintf((dst), sizeof(dst), "%s", (src)); } while(0)

        char mac_print[64];
        char ip_print[64];
        char nm_print[64];
        char nw_print[64];
        char sp_print[64];
        char st_print[64];
        char ty_print[64];

        // For VLAN/PPPoE child, we display the parent's interface name in the MAC column.
        if (inf->parent) {
            snprintf(mac_print, sizeof(mac_print), "%s", inf->parent->iface);
        } else {
            snprintf(mac_print, sizeof(mac_print), "%s", inf->mac_str);
        }

        FIX_NA(inf->ip_str, ip_print);
        FIX_NA(inf->netmask_str, nm_print);
        FIX_NA(inf->network_size_str, nw_print);
        FIX_NA(inf->speed_str, sp_print);
        FIX_NA(inf->status_str, st_print);
        FIX_NA(inf->type_str, ty_print);

        if(strcmp(mac_print, "N/A") == 0){
            snprintf(mac_print, sizeof(mac_print), "-");
        }

        printf("%-*s %-*s %-*s %-*s %-*s %-*s %-*s %-*s\n",
            max_iface_len, inf->iface,
            max_mac_len,   mac_print,
            max_ip_len,    ip_print,
            max_nm_len,    nm_print,
            max_nw_len,    nw_print,
            max_sp_len,    sp_print,
            max_st_len,    st_print,
            max_ty_len,    ty_print
        );
    }

    // Cleanup all dynamically allocated data
    for(int i = 0; i < if_count; i++){
        if(list[i]){
            free(list[i]->iface);
            free(list[i]->mac_str);
            free(list[i]->ip_str);
            free(list[i]->netmask_str);
            free(list[i]->network_size_str);
            free(list[i]->speed_str);
            free(list[i]->status_str);
            free(list[i]->type_str);
            // NOTE: We do not carefully free all parent pointers if they are "dummy" objects.
            // In real production code, you might want to deduplicate and properly manage references.
            free(list[i]);
        }
    }
    free(list);

    if(processed){
        for(int i = 0; i < processed_count; i++){
            free(processed[i]);
        }
        free(processed);
    }
    if(ifaddr) {
        freeifaddrs(ifaddr);
    }

    return 0;
}
