/* SPDX-License-Identifier: Apache-2.0
 *
 * Firmware-Store: Slots in der fwstore-Flash-Partition (Overlay,
 * 512 KiB am Flash-Ende). Je Slot ein 64-Byte-Header (Magic, Groesse,
 * CRC32, Name) gefolgt von den Nutzdaten; der Header wird erst nach
 * erfolgreicher CRC-Pruefung geschrieben, halbe Uploads bleiben
 * dadurch unsichtbar.
 *
 * Schreiben ist sequenziell (ein Upload zur Zeit), Lesen wahlfrei.
 * Alle Funktionen sind untereinander mutex-geschuetzt und duerfen aus
 * beliebigen Threads (nicht ISRs) kommen.
 */
#ifndef CANBLEBERRY_FWSTORE_H_
#define CANBLEBERRY_FWSTORE_H_

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#define FWSTORE_NAME_MAX 43 /* ohne NUL */

struct fwstore_info {
	size_t size;
	uint32_t crc32;
	char name[FWSTORE_NAME_MAX + 1];
};

/* Partition oeffnen und Slot-Geometrie bestimmen. 0 bei Erfolg. */
int fwstore_init(void);

int fwstore_slot_count(void);

/* Nutzdaten-Kapazitaet eines Slots in Bytes. */
size_t fwstore_slot_capacity(void);

/* Info eines Slots. 0 = belegt (*info gefuellt), -ENOENT = leer,
 * sonst negativer Fehler. */
int fwstore_slot_info(int slot, struct fwstore_info *info);

/* Slot loeschen (Flash-Erase des Headers reicht nicht - es wird der
 * ganze Slot geloescht, damit ein Folge-Upload direkt schreiben kann). */
int fwstore_erase(int slot);

/* Upload beginnen: Slot loeschen, Schreibposition auf 0. */
int fwstore_write_begin(int slot);

/* Nutzdaten anhaengen (beliebige Laengen; intern auf die
 * Flash-Schreibgranularitaet gepuffert). */
int fwstore_write(const void *data, size_t len);

/* Upload abschliessen: Puffer flushen, Daten zurueckdrucklesen und CRC
 * pruefen (crc_expected), bei Erfolg Header schreiben. crc_actual darf
 * NULL sein. */
int fwstore_write_end(const char *name, uint32_t crc_expected, uint32_t *crc_actual);

/* Upload verwerfen (Slot bleibt geloescht/ungueltig). */
void fwstore_write_abort(void);

/* Nutzdaten eines belegten Slots lesen (off/len innerhalb size). */
int fwstore_read(int slot, size_t off, void *buf, size_t len);

#endif /* CANBLEBERRY_FWSTORE_H_ */
