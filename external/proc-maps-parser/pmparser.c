/*
 @Author	: ouadimjamal@gmail.com
 @date		: December 2015

Permission to use, copy, modify, distribute, and sell this software and its
documentation for any purpose is hereby granted without fee, provided that
the above copyright notice appear in all copies and that both that
copyright notice and this permission notice appear in supporting
documentation.  No representations are made about the suitability of this
software for any purpose.  It is provided "as is" without express or
implied warranty.
*/

#include "pmparser.h"

#include <stdint.h>

#include "android/log.h"

#define printf(...) __android_log_print(ANDROID_LOG_DEBUG, "TAG", __VA_ARGS__)

#define PMPARSER_ADDR_BUF_SIZE 20
#define PMPARSER_OFFSET_BUF_SIZE 20
#define PMPARSER_INODE_BUF_SIZE 30

static void pmparser_skip_spaces(const char *buf, size_t len, size_t *pos)
{
	while (*pos < len && (buf[*pos] == ' ' || buf[*pos] == '\t')) {
		(*pos)++;
	}
}

static void pmparser_copy_field(const char *buf, size_t len, size_t *pos,
		char *out, size_t out_size, int stop_at_dash)
{
	size_t out_len = 0;

	while (*pos < len && buf[*pos] != '\0' &&
			buf[*pos] != ' ' && buf[*pos] != '\t' && buf[*pos] != '\n' &&
			(!stop_at_dash || buf[*pos] != '-')) {
		if (out_len + 1 < out_size) {
			out[out_len++] = buf[*pos];
		}
		(*pos)++;
	}
	out[out_len] = '\0';
}

static void pmparser_free_list(procmaps_struct *head)
{
	while (head != NULL) {
		procmaps_struct *next = head->next;
		free(head);
		head = next;
	}
}

procmaps_iterator* pmparser_parse(int pid){
	char maps_path[500];
	if(pid>=0 ){
		snprintf(maps_path, sizeof(maps_path), "/proc/%d/maps", pid);
	}else{
		snprintf(maps_path, sizeof(maps_path), "/proc/self/maps");
	}
	FILE* file=fopen(maps_path,"r");
	if(!file){
		fprintf(stderr,"pmparser : cannot open the memory maps, %s\n",strerror(errno));
		return NULL;
	}

	procmaps_struct* list_maps=NULL;
	procmaps_struct* tail=NULL;
	char buf[PROCMAPS_LINE_MAX_LENGTH];
	char addr1[PMPARSER_ADDR_BUF_SIZE],addr2[PMPARSER_ADDR_BUF_SIZE],
		 offset[PMPARSER_OFFSET_BUF_SIZE],inode[PMPARSER_INODE_BUF_SIZE];

	while (fgets(buf, sizeof(buf), file) != NULL) {
		if (strchr(buf, '\n') == NULL && !feof(file)) {
			int c;
			while ((c = fgetc(file)) != '\n' && c != EOF) {
			}
			continue;
		}

		procmaps_struct* tmp=(procmaps_struct*)malloc(sizeof(procmaps_struct));
		if (tmp == NULL) {
			fclose(file);
			pmparser_free_list(list_maps);
			return NULL;
		}
		memset(tmp, 0, sizeof(*tmp));

		_pmparser_split_line(buf,addr1,addr2,tmp->perm,offset, tmp->dev,inode,tmp->pathname);

		unsigned long addr_start = 0, addr_end = 0, offset_val = 0;
		if (sscanf(addr1, "%lx", &addr_start) != 1 ||
			sscanf(addr2, "%lx", &addr_end) != 1 ||
			sscanf(offset, "%lx", &offset_val) != 1) {
			free(tmp);
			continue;
		}
		tmp->addr_start = (void *)(uintptr_t) addr_start;
		tmp->addr_end = (void *)(uintptr_t) addr_end;
		tmp->length = addr_end >= addr_start ? (unsigned long)(addr_end - addr_start) : 0;

		tmp->is_r=(tmp->perm[0]=='r');
		tmp->is_w=(tmp->perm[1]=='w');
		tmp->is_x=(tmp->perm[2]=='x');
		tmp->is_p=(tmp->perm[3]=='p');

		tmp->offset = (long) offset_val;
		if (sscanf(inode, "%lu", &tmp->inode) != 1) {
			tmp->inode = 0;
		}

		tmp->next = NULL;
		if (list_maps == NULL) {
			list_maps = tmp;
		} else {
			tail->next = tmp;
		}
		tail = tmp;
	}

	//close file
	fclose(file);

	procmaps_iterator* maps_it = (procmaps_iterator*)calloc(1, sizeof(procmaps_iterator));
	if (maps_it == NULL) {
		pmparser_free_list(list_maps);
		return NULL;
	}
	maps_it->head = list_maps;
	maps_it->current = list_maps;
	return maps_it;
}


procmaps_struct* pmparser_next(procmaps_iterator* p_procmaps_it){
	if(p_procmaps_it == NULL || p_procmaps_it->current == NULL)
		return NULL;
	procmaps_struct* p_current = p_procmaps_it->current;
	p_procmaps_it->current = p_procmaps_it->current->next;
	return p_current;
}



void pmparser_free(procmaps_iterator* p_procmaps_it){
	if (p_procmaps_it == NULL) return;
	pmparser_free_list(p_procmaps_it->head);
	p_procmaps_it->head = NULL;
	p_procmaps_it->current = NULL;
	free(p_procmaps_it);
}


void _pmparser_split_line(
		char*buf,char*addr1,char*addr2,
		char*perm,char* offset,char* device,char*inode,
		char* pathname){
	size_t i = 0;
	const size_t len = strlen(buf);

	pmparser_skip_spaces(buf, len, &i);
	pmparser_copy_field(buf, len, &i, addr1, PMPARSER_ADDR_BUF_SIZE, 1);
	if (i < len && buf[i] == '-') {
		i++;
	}
	pmparser_copy_field(buf, len, &i, addr2, PMPARSER_ADDR_BUF_SIZE, 0);

	pmparser_skip_spaces(buf, len, &i);
	pmparser_copy_field(buf, len, &i, perm, 5, 0);

	pmparser_skip_spaces(buf, len, &i);
	pmparser_copy_field(buf, len, &i, offset, PMPARSER_OFFSET_BUF_SIZE, 0);

	pmparser_skip_spaces(buf, len, &i);
	pmparser_copy_field(buf, len, &i, device, 12, 0);

	pmparser_skip_spaces(buf, len, &i);
	pmparser_copy_field(buf, len, &i, inode, PMPARSER_INODE_BUF_SIZE, 0);

	pmparser_skip_spaces(buf, len, &i);
	pmparser_copy_field(buf, len, &i, pathname, PATH_MAX, 0);
}

void pmparser_print(procmaps_struct* map, int order){

	procmaps_struct* tmp=map;
	int id=0;
	if(order<0) order=-1;
	while(tmp!=NULL){
		//(unsigned long) tmp->addr_start;
		if(order==id || order==-1){
			printf("Backed by:\t%s\n",strlen(tmp->pathname)==0?"[anonym*]":tmp->pathname);
			printf("Range:\t\t%p-%p\n",tmp->addr_start,tmp->addr_end);
			printf("Length:\t\t%lu\n",tmp->length);
			printf("Offset:\t\t%ld\n",tmp->offset);
			printf("Permissions:\t%s\n",tmp->perm);
			printf("Inode:\t\t%lu\n",tmp->inode);
			printf("Device:\t\t%s\n",tmp->dev);
		}
		if(order!=-1 && id>order)
			tmp=NULL;
		else if(order==-1){
			printf("#################################\n");
			tmp=tmp->next;
		}else tmp=tmp->next;

		id++;
	}
}
