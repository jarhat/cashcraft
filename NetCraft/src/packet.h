#ifndef NETCRAFT_PACKET_H
#define NETCRAFT_PACKET_H

#define NETCRAFT_PAGE_SIZE 16384

int decode_page(const char *hex, char output[NETCRAFT_PAGE_SIZE + 1]);

#endif
