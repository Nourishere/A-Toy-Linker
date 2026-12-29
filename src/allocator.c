/*
 * Simple UNIX-style storage allocation
 *
 * Storage allocation is the step in which the linker decides the memory
 * layout of the final output file.
 *
 * NOTE: The current version only addresses .text, .data, and .bss segments.
 * 	.text starts at 0x1000
 * 	.data starts at 0x1000 + sizeof(.text) -> aligned to 0x1000
 * 	.bss starts at sizeof(.data) -> 0x04 byte aligned
 */

#include <allocator.h>
#include <parser.h>
#include <ds.h>
#include <stdlib.h>
#include <string.h>

#define NAME_BUFF_LEN 128

#define ALIGN_UP(value, alignment) \
		(((value) + (alignment) - 1) & ~((alignment) - 1))

segments_list *seg_list = 0;

// The current offset in the table that is used
static unsigned int sym_table_offset = 0;

// The global segments double array
extern char **segments;

// The global symbols double array
extern char **symbols;

// The global data array (data per file)
extern uint32_t *data;

// An array of symbol pointers (acts as a symbol table)
symbol *symbol_table[SYMBOL_TABLE_SIZE];

static int add_segment(void);
static void add_to_symbol_table(int nosyms);

void set_file_allocation_data(int *meta, char *file_name)
{
	int line_offset;
	if (!meta) {
		puts("Error procssing meta data");
		exit(1);
	}
	// As this function is called per input_file, we can use all
	// the arrays from the parser module
	if (!segments || !symbols)
		exit(1);

	add_segment();
	add_to_symbol_table(meta[NOSYMS]);

	segments_list *tail = seg_list;
	while (tail->next)
		tail = tail->next;

	// Copy file name
	strncpy(tail->file_name, file_name, strlen(file_name));

	char **temp = segments;
	for (int i = 0; temp[i] && i < meta[NOSEGS]; i++) {
		// Copy segment name
		strncpy(tail->name[i], &segments[i][NOSEGS],
			strlen(&segments[i][NOSEGS]));
		// Copy address
		line_offset = index_buffer(NOSYMS, segments[i]);
		// Copy size
		line_offset = index_buffer(2, segments[i]);
		tail->size[i] = atoi(&segments[i][line_offset]);
		// Copy data
		tail->data[i] = data[i];

		// Address is calculated later in `allocate`
		tail->load_addr[i] = 0;
	}
}

// Calculate and write segment data to output file
// Update seg_list to contain the calculated load addresses
void allocate(FILE *obj)
{
	uint32_t text_start;
	uint32_t data_start;
	uint32_t bss_start;
	uint32_t text_size = 0;
	uint32_t data_size = 0;
	uint32_t offset_addr = 0;

	segments_list *temp = seg_list;

	while (temp) {
		text_size += temp->size[0];
		data_size += temp->size[1];
		temp = temp->next;
	}

	text_start = 0x1000;
	data_start = ALIGN_UP(text_start + text_size, 0x1000);
	bss_start = ALIGN_UP(data_start + data_size, 0x04);

	// Write .text
	fseek(obj, text_start, SEEK_SET);
	temp = seg_list;
	while (temp) {
		temp->load_addr[0] = text_start + offset_addr;
		uint32_t text = temp->data[0];
		while (text) {
			fputc(text & 0xFF, obj);
			text >>= 8;
			offset_addr += 1;
		}

		temp = temp->next;
	}

	offset_addr = 0;
	// Write .data
	fseek(obj, data_start, SEEK_SET);
	temp = seg_list;
	while (temp) {
		temp->load_addr[1] = data_start + offset_addr;
		uint32_t data = temp->data[1];
		while (data) {
			fputc(data & 0xFF, obj);
			data >>= 8;
			offset_addr += 1;
		}
		temp = temp->next;
	}

	offset_addr = 0;
	// Write .bss
	fseek(obj, bss_start, SEEK_SET);
	temp = seg_list;
	while (temp) {
		temp->load_addr[2] = bss_start + offset_addr;
		uint32_t bss = temp->data[2];
		while (bss) {
			fputc(bss & 0xFF, obj);
			bss >>= 8;
			offset_addr += 1;
		}
		temp = temp->next;
	}

}

// Add symbols of a file to symbol table
static void add_to_symbol_table(int nosyms)
{
	for (int i = 0; i < nosyms; i++) {
		// Allocate a new spot in the table
		symbol_table[sym_table_offset] = malloc(sizeof(struct symbol));
		symbol_table[sym_table_offset]->name = malloc(NAME_BUFF_LEN);

		int sym_index = index_buffer(0, symbols[i]);
		// Copy the name
		strncpy(symbol_table[sym_table_offset]->name,
			&symbols[i][sym_index],
			strlen(&symbols[i][sym_index]));
		// Copy the value
		sym_index = index_buffer(1, symbols[i]);
		symbol_table[sym_table_offset]->value = atoi(&symbols[i][sym_index]);
		// Copy the segment number
		sym_index = index_buffer(2, symbols[i]);
		symbol_table[sym_table_offset]->segment = atoi(&symbols[i][sym_index]);
		// Copy the type
		sym_index = index_buffer(3, symbols[i]);
		if (strncmp(&symbols[i][sym_index], "U", 1)) {
			symbol_table[sym_table_offset]->type = U;
		} else if (strncmp(&symbols[i][sym_index], "D", 1)) {
			symbol_table[sym_table_offset]->type = D;
		} else {
			exit(1);
		}

		sym_table_offset += 1;
	}
}

// Clean the segments linked list
void clean_segments_list(void)
{
	segments_list *temp = seg_list;
	segments_list *temp_next;
	while (temp) {
		for (int i = 0; i < NUM_SEGS_PER_FILE; i++) {
			free(temp->name[i]);
		}
		free(temp->file_name);
		free(temp->load_addr);
		free(temp->name);
		free(temp->size);
		free(temp->data);

		temp_next = temp->next;
		free(temp);
		temp = temp_next;
	}
}

void clean_symbol_table(void)
{
	for (unsigned int i = 0; i < sym_table_offset; i++) {
		free(symbol_table[i]->name);
		free(symbol_table[i]);
	}
}

static int add_segment(void)
{
	segments_list *temp, *new;
	if (seg_list == 0) {	// first node
		seg_list = (segments_list *) malloc(sizeof(segments_list));
		if (!seg_list)
			return 1;
		seg_list->next = 0;
		new = seg_list;
	} else {
		temp = seg_list;
		while (temp->next)
			temp = temp->next;
		new = (segments_list *) malloc(sizeof(segments_list));
		if (!new)
			return 1;
		temp->next = new;
		new->next = 0;
	}
	new->data = (uint32_t *) calloc(MAX_NUM_SEGS, sizeof(uint32_t));
	new->file_name = (char *)calloc(NAME_BUFF_LEN, sizeof(char));

	// Allocate space for all segment names in the given input file
	new->name = (char **)calloc(NUM_SEGS_PER_FILE, sizeof(char *));
	for (int i = 0; i < NUM_SEGS_PER_FILE; i++)
		new->name[i] = (char *)calloc(NAME_BUFF_LEN, sizeof(char));

	// Allocate space for the array of sizes and array of addresses
	new->size = (uint32_t *) calloc(NUM_SEGS_PER_FILE, sizeof(uint32_t));
	new->load_addr =
	    (uint32_t *) calloc(NUM_SEGS_PER_FILE, sizeof(uint32_t));
	if (!new || !new->name || !new->file_name)
		return 1;

	return 0;
}
