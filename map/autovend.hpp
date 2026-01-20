// Copyright (c) RomuloSM
// Email: romulodevel@gmail.com - romulo@rsmdeveloper.com.br
// Site: https://www.rsmdeveloper.com.br
// Facebook: https://www.facebook.com/RomuloDevel
// rAthena: https://rathena.org/board/profile/6097-sbk_/

#ifndef	_AUTOVEND_HPP_
#define	_AUTOVEND_HPP_

#include <common/cbasetypes.hpp>
#include <common/db.hpp>
#include <common/mmo.hpp>

#include "map.hpp" // struct block_list
#include "status.hpp" // class status_change
#include "unit.hpp" // struct unit_data

#define AV_LOAD_MODE 1

extern std::unordered_map<uint32, int32> autovend_chars;
extern std::unordered_map<uint32, int32> autovend_accs;
extern std::unordered_map<uint32, int32> autovend_npcs;

class map_session_data;
struct block_list;
struct view_data;
class status_change;
struct mail_message;

struct s_autovend_data_items {
	short index;
	t_itemid nameid;
	uint32 value;
	uint32 amount;
};

struct s_autovend_data {
	int16 type; // 0 vending / 1 buying
	uint32 char_id;
	uint32 account_id;
	struct item items_cart[MAX_VENDING];
	struct s_autovend_data_items vending[MAX_VENDING];
	char message[MESSAGE_SIZE];
	t_itemid extended_vending;
	int vend_num, cart_num;
	// Buyingstore
	int zenylimit;
	unsigned char slots;
};

extern std::vector<mail_message> autovend_mail_db;

uint32 autovend_get_charid(uint32 npc_id);
uint32 autovend_get_npcid(uint32 char_id);
uint32 autovend_get_aid(uint32 account_id);

int8 autovend_vending_create(map_session_data* sd, bool reopen);
void autovend_destroy(struct npc_data *nd);
void autovend_vending_listreq(map_session_data* sd, int id);
void autovend_purchasereq(map_session_data* sd, uint32 npc_id, uint32 char_id, const uint8* data, int count);
void autovend_buyingstore_trade( map_session_data* sd, uint32 npc_id, uint32 char_id, const struct PACKET_CZ_REQ_TRADE_BUYING_STORE_sub* itemlist, unsigned int count );
void autovend_item_back(struct npc_data* nd);
void autovend_zeny_back(struct npc_data* nd);
bool autovend_searchall(map_session_data* sd, const struct s_search_store_search* s, const struct npc_data* nd, int16 type);
bool autovend_click(map_session_data *sd, struct npc_data *nd);
bool autovend_close(struct npc_data *nd);
int autovend_init(void);

void do_init_autovend(void);
void do_final_autovend(void);


#endif
