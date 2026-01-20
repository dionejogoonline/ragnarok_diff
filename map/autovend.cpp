// Copyright (c) RomuloSM
// Email: romulodevel@gmail.com - romulo@rsmdeveloper.com.br
// Site: https://www.rsmdeveloper.com.br
// Facebook: https://www.facebook.com/RomuloDevel
// rAthena: https://rathena.org/board/profile/6097-sbk_/

#include "autovend.hpp"

#include <stdlib.h> // atoi
#include <sstream>

#include <common/malloc.hpp> // aMalloc, aFree
#include <common/nullpo.hpp>
#include <common/showmsg.hpp> // ShowInfo
#include <common/strlib.hpp>
#include <common/timer.hpp>  // DIFF_TICK
#include <common/utils.hpp>

#include "achievement.hpp"
#include "battle.hpp"
#include "buyingstore.hpp"
#include "chrif.hpp"
#include "clif.hpp"
#include "intif.hpp" //mail send
#include "itemdb.hpp"
#include "log.hpp"
#include "npc.hpp"
#include "pc.hpp"
#include "pc_groups.hpp"
#include "vending.hpp"

using namespace rathena;

std::unordered_map<uint32, int32> autovend_chars;
std::unordered_map<uint32, int32> autovend_accs;
std::unordered_map<uint32, int32> autovend_npcs;
std::vector<mail_message> autovend_mail_db;

/// failure constants for clif functions
enum e_buyingstore_failure
{
	BUYINGSTORE_CREATE               = 1,  // "Failed to open buying store."
	BUYINGSTORE_CREATE_OVERWEIGHT    = 2,  // "Total amount of then possessed items exceeds the weight limit by %d. Please re-enter."
	BUYINGSTORE_TRADE_BUYER_ZENY     = 3,  // "All items within the buy limit were purchased."
	BUYINGSTORE_TRADE_BUYER_NO_ITEMS = 4,  // "All items were purchased."
	BUYINGSTORE_TRADE_SELLER_FAILED  = 5,  // "The deal has failed."
	BUYINGSTORE_TRADE_SELLER_COUNT   = 6,  // "The trade failed, because the entered amount of item %s is higher, than the buyer is willing to buy."
	BUYINGSTORE_TRADE_SELLER_ZENY    = 7,  // "The trade failed, because the buyer is lacking required balance."
	BUYINGSTORE_CREATE_NO_INFO       = 8,  // "No sale (purchase) information available."
};

static const t_itemid buyingstore_blankslots[MAX_SLOTS] = { 0 };

/**
 * Get Autovend Char Id.
 * @param npc_id: NPC Id
 * @return 0 or char_id
 */
uint32 autovend_get_charid(uint32 npc_id) {
	if( autovend_npcs.find(npc_id) != autovend_npcs.end() )
		return autovend_npcs[npc_id];

	return 0;
}

/**
 * Get Autovend Account Id.
 * @param account_id: Account Id.
 * @return 0 or npc_id
 */
uint32 autovend_get_aid(uint32 account_id) {
	if( autovend_accs.find(account_id) != autovend_accs.end() )
		return autovend_accs[account_id];

	return 0;
}

/**
 * Get Autovend NPC Id.
 * @param npc_id: Char Id
 * @return 0 or npc_id
 */
uint32 autovend_get_npcid(uint32 char_id) {
	if(autovend_chars.find(char_id) != autovend_chars.end() )
		return autovend_chars[char_id];

	return 0;
}

/*==========================================
 * Delete item on cart for given index.
 *------------------------------------------*/
static void autovend_delitem(struct npc_data *nd,int n,int amount)
{
	nullpo_retv(nd);

	if(nd->u.autovend.items_cart[n].nameid == 0 || nd->u.autovend.items_cart[n].amount < amount)
		return;

	nd->u.autovend.items_cart[n].amount -= amount;
	if(nd->u.autovend.items_cart[n].amount <= 0) {
		memset(&nd->u.autovend.items_cart[n],0,sizeof(nd->u.autovend.items_cart[0]));
		nd->u.autovend.cart_num--; // rever
	}
}

/**
 * Player setup a new autovend
 * @param sd : player opening the shop
 * @param message : shop title
 * @param data : itemlist data
 *	data := {<index>.w <amount>.w <value>.l}[count]
 * @param count : number of different items
 * @return 0 If success, 1 - Cannot open (die, not state.prevend, trading), 2 - No cart, 3 - Count issue, 4 - Cart data isn't saved yet, 5 - No valid item found
 */
int8 autovend_vending_create(map_session_data* sd, bool reopen) {
	nullpo_retr(1,sd);

	int type;
	if( sd->state.vending )
		type = 0;
	else if( sd->state.buyingstore )
		type = 1;
	else { //check if player is vending or buying
		clif_messagecolor(sd, color_table[COLOR_RED], msg_txt(sd,1979), false, SELF);
		return 1;
	}

	if ( pc_isdead(sd) ) { //add check existing stall
		clif_messagecolor(sd, color_table[COLOR_RED], msg_txt(sd,1979), false, SELF);
		return 1;
	}

	if( autovend_get_npcid(sd->status.char_id) ){
		clif_messagecolor(sd, color_table[COLOR_RED], msg_txt(sd,1977), false, SELF);
		return 1;
	}
	
	if(map_getmapflag(sd->m, MF_NOAUTOVEND) || map_getmapflag(sd->m, MF_AUTOTRADE)) {
		clif_messagecolor(sd, color_table[COLOR_RED], msg_txt(sd,1978), false, SELF);
		return 1;
	}

	int count = 0;
	if (type) { // Buyingstore
		for (int i = 0; i < sd->buyingstore.slots; i++) {
			struct item_data* i_data = itemdb_search(sd->buyingstore.items[i].nameid);

			if( i_data == nullptr ) {
				continue;
			}

			count++;
		}
	}
	else { // Vending
		for (int i = 0; i < sd->vend_num; i++) {
			struct item_data *i_data = itemdb_search(sd->cart.u.items_cart[sd->vending[i].index].nameid);

			if (i_data == nullptr) {
				continue;
			}

			count++;
		}
	}

	if( count < 1 || count > MAX_VENDING ) { // invalid item count
		clif_messagecolor(sd, color_table[COLOR_RED], msg_txt(sd,1979), false, SELF);
		clif_skill_fail(*sd, EX_AUTOVEND, USESKILL_FAIL_LEVEL, 0);
		return 3;
	}

	struct npc_data *nd;
	CREATE(nd, struct npc_data, 1);
	new (nd) npc_data();

	nd->id = npc_get_new_npc_id();

	nd->ud.dir = sd->ud.dir;
	nd->m = sd->m;
	nd->x = sd->x;
	nd->y = sd->y;
	nd->type = BL_NPC;
	nd->u.autovend.char_id = sd->status.char_id;
	nd->u.autovend.account_id = sd->status.account_id;
	nd->u.autovend.type = type;
	nd->u.autovend.extended_vending = battle_config.extended_autovend_enable ? sd->extended_vend.nameid : 0;
	nd->u.autovend.zenylimit = sd->buyingstore.zenylimit;
	nd->u.autovend.slots = sd->vend_num;

	safestrncpy(nd->name, sd->status.name, sizeof(nd->name));
	safestrncpy(nd->u.autovend.message, sd->message, sizeof(nd->name));

	nd->class_ = sd->status.class_;
	nd->speed = DEFAULT_NPC_WALK_SPEED;
	nd->subtype = NPCTYPE_AUTOVEND;

	nd->dynamicnpc.owner_char_id = 0;
	nd->dynamicnpc.last_interaction = 0;
	nd->dynamicnpc.removal_tid = INVALID_TIMER;

	memset(nd->u.autovend.vending, '\0', sizeof(nd->u.autovend.vending));
	memset(nd->u.autovend.items_cart, '\0', sizeof(nd->u.autovend.items_cart));

	if( !reopen ) {
		if (type) { // Buyingstore
			for (int i = 0, count = 0; i < sd->buyingstore.slots; i++) {
				struct item_data *i_data = itemdb_search(sd->buyingstore.items[i].nameid );

				if( i_data == nullptr ){
					continue;
				}

				memset(&nd->u.autovend.items_cart[count], '\0', sizeof(item));

				nd->u.autovend.vending[count].index = count;
				nd->u.autovend.vending[count].nameid = i_data->nameid;
				nd->u.autovend.vending[count].value = sd->buyingstore.items[i].price;
				nd->u.autovend.vending[count].amount = sd->buyingstore.items[i].amount;
				nd->u.autovend.items_cart[count].nameid = i_data->nameid;
				nd->u.autovend.items_cart[count].amount = sd->buyingstore.items[i].amount;
				count++;
			}

			if( battle_config.extended_autovend_enable && nd->u.autovend.extended_vending ) {
				if(nd->u.autovend.extended_vending == battle_config.item_zeny || !nd->u.autovend.extended_vending)
					pc_payzeny(sd, nd->u.autovend.zenylimit, LOG_TYPE_VENDING, nd->u.autovend.char_id);
				else if( nd->u.autovend.extended_vending == battle_config.item_cash )
					pc_paycash(sd, nd->u.autovend.zenylimit, 0, LOG_TYPE_VENDING);
				else
					pc_delitem_sub(*sd, nd->u.autovend.extended_vending, nd->u.autovend.zenylimit, 0, 6, LOG_TYPE_VENDING);
			}
			else {
				pc_payzeny(sd, nd->u.autovend.zenylimit, LOG_TYPE_VENDING, nd->u.autovend.char_id);
			}
		}
		else { // Vending
			for (int i = 0, count = 0; i < sd->vend_num; i++) {
				int index = sd->vending[i].index;
				struct item_data *i_data = itemdb_search(sd->cart.u.items_cart[index].nameid );

				if( i_data == nullptr ){
					continue;
				}

				memcpy(&nd->u.autovend.items_cart[count], &sd->cart.u.items_cart[index], sizeof(item));
				nd->u.autovend.vending[count].index = count;
				nd->u.autovend.vending[count].nameid = i_data->nameid;
				nd->u.autovend.vending[count].value = sd->vending[i].value;
				nd->u.autovend.vending[count].amount = sd->vending[i].amount;
				nd->u.autovend.items_cart[count].amount = sd->vending[i].amount;
				pc_cart_delitem(sd, index, sd->vending[i].amount, 0, LOG_TYPE_VENDING);
				count++;
			}
		}
	}
	else {
		for (int i = 0, count = 0; i < sd->vend_num; i++) {
			int index = sd->vending[i].index;
			struct item_data *i_data = itemdb_search(sd->cart.u.items_cart[index].nameid );

			if( i_data == nullptr ){
				continue;
			}

			memcpy(&nd->u.autovend.items_cart[count], &sd->cart.u.items_cart[index], sizeof(item));
			nd->u.autovend.vending[count].index = count;
			nd->u.autovend.vending[count].nameid = i_data->nameid;
			nd->u.autovend.vending[count].value = sd->vending[i].value;
			nd->u.autovend.vending[count].amount = sd->vending[i].amount;
			nd->u.autovend.items_cart[count].amount = sd->vending[i].amount;
			count++;
		}
	}

	nd->u.autovend.vend_num = nd->u.autovend.cart_num = count;

	map_addnpc(nd->m, nd);
	if(map_addblock(nd)) {
		return 1;
	}

	status_set_viewdata(nd, nd->class_);
	unit_dataset(nd);

	clif_spawn(nd);

	nd->level = sd->status.base_level;
	nd->vd.sex = sd->vd.sex;
	clif_changelook(nd, LOOK_HAIR, sd->vd.look[LOOK_HAIR]);
	clif_changelook(nd, LOOK_HAIR_COLOR, sd->vd.look[LOOK_HAIR_COLOR]);
	clif_changelook(nd, LOOK_CLOTHES_COLOR, sd->vd.look[LOOK_CLOTHES_COLOR]);
	clif_changelook(nd, LOOK_HEAD_BOTTOM, sd->status.head_bottom);
	clif_changelook(nd, LOOK_HEAD_TOP, sd->status.head_top);
	clif_changelook(nd, LOOK_HEAD_MID, sd->status.head_mid);
	//clif_changelook(&nd->bl, LOOK_ROBE, sd->status.robe);
	clif_changelook(nd, LOOK_BODY2, sd->vd.look[LOOK_BODY2]);
	unit_setdir(nd, sd->ud.dir);

	if( !sd->extended_vend.cartid && sd->sc.getSCE(SC_PUSH_CART) )
		sd->extended_vend.cartid = sd->sc.getSCE(SC_PUSH_CART)->val1;

	if( sd->extended_vend.cartid )
		sc_start(nd, nd, SC_PUSH_CART, 100, sd->extended_vend.cartid, INFINITE_TICK);

	unit_refresh(nd);

	if( nd->u.autovend.type )
		clif_buyingstore_npc(nd);
	else
		clif_showvendingboard_npc(nd);

	// Cache Chars & NPC's
	autovend_chars[sd->status.char_id] = nd->id;
	autovend_accs[sd->status.account_id] = nd->id;
	autovend_npcs[nd->id] = sd->status.char_id;

	if( !reopen && type && nd->u.autovend.extended_vending )
		pc_delitem_sub(*sd, nd->u.autovend.extended_vending, nd->u.autovend.zenylimit, 0, 6, LOG_TYPE_BUYING_STORE, false, true);

	// Close Vending
	if( type )
		buyingstore_close(sd);
	else
		vending_closevending(sd);

	// Create Sql Data
	char message_sql[MESSAGE_SIZE*2];

	Sql_EscapeString( mmysql_handle, message_sql, sd->message );

	if( Sql_Query( mmysql_handle, "INSERT INTO `%s`(`id`, `char_id`, `account_id`, `type`, `class`, `sex`, `map`, `x`, `y`,"
								  "`title`, `hair`, `hair_color`, `body`, `body_direction`, `weapon`, `shield`, `head_top`, `head_mid`, `head_bottom`,"
								  "`clothes_color`, `name`, `cart`, `limit`, `extended_vending_item`) "
		"VALUES( %d, %d, %d, %d, %d, '%c', '%s', %d, %d, '%s', %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, '%s', %d, %d, %u)",
		autovend_table, nd->id, sd->status.char_id, sd->status.account_id, type, sd->status.class_, sd->vd.sex == SEX_FEMALE ? 'F' : 'M', mapindex_id2name(sd->mapindex), sd->x, sd->y,
		message_sql, sd->vd.look[LOOK_HAIR], sd->vd.look[LOOK_HAIR_COLOR], sd->vd.look[LOOK_BODY2], sd->ud.dir, sd->vd.look[LOOK_WEAPON], sd->vd.look[LOOK_SHIELD], sd->status.head_top, sd->status.head_mid, sd->status.head_bottom,
		sd->vd.look[LOOK_CLOTHES_COLOR], sd->status.name, sd->extended_vend.cartid, nd->u.autovend.zenylimit, nd->u.autovend.extended_vending) != SQL_SUCCESS ) {
		Sql_ShowDebug(mmysql_handle);
		clif_messagecolor(sd, color_table[COLOR_RED], msg_txt(sd,1953), false, SELF);
		clif_skill_fail(*sd, EX_AUTOVEND, USESKILL_FAIL_LEVEL, 0); // custom reply packet
		autovend_close(nd);
		return 5;
	}

	StringBuf buf;
	StringBuf_Init(&buf);
	StringBuf_Printf(&buf, "INSERT INTO `%s`(`autovend_id`,`index`,`nameid`,`amount`,`identify`,`refine`,`attribute`", autovend_items_table);
	for( int l = 0; l < MAX_SLOTS; ++l )
		StringBuf_Printf(&buf, ", `card%d`", l);
	for( int l = 0; l < MAX_ITEM_RDM_OPT; ++l ) {
		StringBuf_Printf(&buf, ", `option_id%d`", l);
		StringBuf_Printf(&buf, ", `option_val%d`", l);
		StringBuf_Printf(&buf, ", `option_parm%d`", l);
	}
	StringBuf_Printf(&buf, ",`expire_time`,`bound`,`unique_id`,`enchantgrade`,`price`) VALUES", autovend_items_table);
	for (int j = 0; j < count; j++) {
		StringBuf_Printf(&buf, "(%d, %d, %u, %d, %d, %d, %d",
			nd->id, j, nd->u.autovend.items_cart[j].nameid, nd->u.autovend.vending[j].amount, nd->u.autovend.items_cart[j].identify, nd->u.autovend.items_cart[j].refine, nd->u.autovend.items_cart[j].attribute);
		for( int k = 0; k < MAX_SLOTS; ++k )
			StringBuf_Printf(&buf, ", %u", nd->u.autovend.items_cart[j].card[k]);
		for( int k = 0; k < MAX_ITEM_RDM_OPT; ++k ) {
			StringBuf_Printf(&buf, ", %d", nd->u.autovend.items_cart[j].option[k].id);
			StringBuf_Printf(&buf, ", %d", nd->u.autovend.items_cart[j].option[k].value);
			StringBuf_Printf(&buf, ", %d", nd->u.autovend.items_cart[j].option[k].param);
		}
		StringBuf_Printf(&buf, ", %u, %d , '%" PRIu64 "', %d, %d)",
			nd->u.autovend.items_cart[j].expire_time, nd->u.autovend.items_cart[j].bound, nd->u.autovend.items_cart[j].unique_id, nd->u.autovend.items_cart[j].enchantgrade, nd->u.autovend.vending[j].value);
		if (j < (count-1))
			StringBuf_AppendStr(&buf, ",");
	}
	if (SQL_ERROR == Sql_QueryStr(mmysql_handle, StringBuf_Value(&buf))){
		Sql_ShowDebug(mmysql_handle);
		clif_messagecolor(sd, color_table[COLOR_RED], msg_txt(sd,1954), false, SELF);
		clif_skill_fail(*sd, EX_AUTOVEND, USESKILL_FAIL_LEVEL, 0); // custom reply packet
		autovend_close(nd);
		return 5;
	}

	clif_refresh(sd);
	return 0;
}

/**
 * Destroys Autovend
 * @param nd: Npc data
 */
void autovend_destroy(struct npc_data *nd) {
	nullpo_retv(nd);

	uint32 npc_id = nd->id;
	uint32 char_id = nd->u.autovend.char_id;
	uint32 account_id = nd->u.autovend.account_id;

	autovend_npcs.erase(npc_id);
	autovend_chars.erase(char_id);
	autovend_accs.erase(account_id);

	if( nd->u.autovend.type )
		autovend_zeny_back(nd);
	else
		autovend_item_back(nd);

	if ( Sql_Query(mmysql_handle, "DELETE FROM `%s` WHERE `id`='%d'", autovend_table, nd->id) != SQL_SUCCESS ) {
		Sql_ShowDebug(mmysql_handle);
	}

	if ( Sql_Query(mmysql_handle, "DELETE FROM `%s` WHERE `autovend_id`='%d'", autovend_items_table, nd->id) != SQL_SUCCESS ) {
		Sql_ShowDebug(mmysql_handle);
	}

	int i;
	struct map_data *mapdata = map_getmapdata(nd->m);

	clif_specialeffect(nd, EF_TELEPORTATION, AREA);
	clif_clearunit_area( *nd, CLR_OUTSIGHT );
	map_delblock(nd);

	ARR_FIND( 0, mapdata->npc_num, i, mapdata->npc[i] == nd );
	if( !(i == mapdata->npc_num) ) {
		mapdata->npc_num--;
		mapdata->npc[i] = mapdata->npc[mapdata->npc_num];
		mapdata->npc[mapdata->npc_num] = nullptr;
	}
	map_deliddb(nd);
	aFree(nd);
}

/**
 * Player request a autovend item list
 * @param sd : player requestion the list
 * @param id : vender account id (gid)
 */
void autovend_vending_listreq(map_session_data* sd, int id) {
	nullpo_retv(sd);
	struct npc_data* nd;

	if( (nd = map_id2nd(id)) == NULL )
		return;

	if (!pc_can_give_items(sd)) { //check if both GMs are allowed to trade
		clif_messagecolor(sd, color_table[COLOR_RED], msg_txt(sd,246), false, SELF);
		return;
	}

	if( battle_config.extended_autovend_enable && nd->u.autovend.extended_vending ) {
		char output[1024];
		sprintf(output, msg_txt(sd,1751), nd->name, itemdb_ename(nd->u.autovend.extended_vending));
		if( battle_config.extended_autovend_broadcast )
			clif_broadcast(sd, output, (int)strlen(output) + 1, 0x10, SELF);
		else
			clif_messagecolor(sd, color_table[COLOR_CYAN], output, false, SELF);
	}

	sd->vended_id = id;  // register vending uid

	clif_autovend_vendinglist( *sd, nd );
}

/**
 * Purchase item(s) from a shop
 * @param sd : buyer player session
 * @param aid : npc id of vender
 * @param uid : char id of npc
 * @param data : items data who would like to purchase \n
 *	data := {<index>.w <amount>.w }[count]
 * @param count : number of different items he's trying to buy
 */
void autovend_purchasereq(map_session_data* sd, uint32 npc_id, uint32 char_id, const uint8* data, int count) {
	int i, j, cursor, w, new_ = 0, blank, mailprofit = 0, vend_list[MAX_VENDING];
	double z;
	struct s_autovend_data_items vending[MAX_VENDING]; // against duplicate packets
	struct npc_data *nd = map_id2nd(npc_id);
	map_session_data* vsd = NULL;

	// [RomuloSM]: Extended Vending
	struct mail_message msg_vendor = {};
	std::ostringstream stream;
	char output[1024];
	double total = 0;

	nullpo_retv(sd);

	if( nd == nullptr || nd->subtype != NPCTYPE_AUTOVEND || nd->u.autovend.type != 0 )
		return; // invalid shop

	if( nd->id != npc_id ) { // shop has changed
		clif_buyvending( *sd, 0, 0, PURCHASEMC_STORE_INCORRECT );  // store information was incorrect
		return;
	}

	vsd = map_charid2sd(char_id);

	if( !searchstore_queryremote(*sd, npc_id) && ( sd->m != nd->m || !check_distance_bl(sd, nd, AREA_SIZE) ) )
		return; // shop too far away

	searchstore_clearremote(*sd);

	if( count < 1 || count > MAX_VENDING || count > nd->u.autovend.vend_num )
		return; // invalid amount of purchased items

	blank = pc_inventoryblank(sd); //number of free cells in the buyer's inventory

	// duplicate item in vending to check hacker with multiple packets
	memcpy(&vending, &nd->u.autovend.vending, sizeof(nd->u.autovend.vending)); // copy vending list

	// some checks
	z = 0.; // zeny counter
	w = 0;  // weight counter
	for( i = 0; i < count; i++ ) {
		short amount = *(uint16*)(data + 4*i + 0);
		short idx    = *(uint16*)(data + 4*i + 2);
		idx -= 2;

		if( amount <= 0 )
			return;

		// check of item index in the cart
		if( idx < 0 || idx >= MAX_CART )
			return;

		ARR_FIND( 0, nd->u.autovend.vend_num, j, nd->u.autovend.vending[j].index == idx );
		if( j == nd->u.autovend.vend_num )
			return; //picked non-existing item
		else
			vend_list[i] = j;

		z += ((double)nd->u.autovend.vending[j].value * (double)amount);
		// REFAZER AQUI, POIS A CHECAGEM DEVE SER FEITA DE ACORDO COM O ZENY LIMIT ANTA!
		// [RomuloSM]: Extended Vending
		if( battle_config.extended_autovend_enable && nd->u.autovend.extended_vending ) {
			if( nd->u.autovend.extended_vending == battle_config.item_zeny ) {
				if( (double)sd->status.zeny < z  || z < 0. || (double)MAX_ZENY < z ) {
					sprintf(output, msg_txt(sd,1758), itemdb_ename(nd->u.autovend.extended_vending));
					clif_messagecolor(sd, color_table[COLOR_RED], output, false, SELF);
					//clif_buyvending(sd, idx, amount, 1); // you don't have enough zeny
					return;
				}
			}
			else if(nd->u.autovend.extended_vending == battle_config.item_cash ) {
				if( z > sd->cashPoints || z < 0. || (double)MAX_ZENY < z ) {
					sprintf(output, msg_txt(sd,1758), itemdb_ename(nd->u.autovend.extended_vending));
					clif_messagecolor(sd, color_table[COLOR_RED], output, false, SELF);
					return;
				}
			}
			else {
				int loot_count = 0, vsd_w = 0;
				loot_count = pc_countitem(*sd, nd->u.autovend.extended_vending, false, true);
 
				if(z > loot_count || z < 0 ) {
					sprintf(output, msg_txt(sd,1758), itemdb_ename(nd->u.autovend.extended_vending));
					clif_messagecolor(sd, color_table[COLOR_RED], output, false, SELF);
					return;
				}
			}
 		}
		else {
			if( (double)sd->status.zeny < z  || z < 0. || (double)MAX_ZENY < z ) {
				sprintf(output, msg_txt(sd,1758), itemdb_ename(nd->u.autovend.extended_vending));
				clif_messagecolor(sd, color_table[COLOR_RED], output, false, SELF);
				return;
			}
 		}

		w += itemdb_weight(nd->u.autovend.items_cart[idx].amount) * amount;
		if( w + sd->weight > sd->max_weight ) {
			clif_buyvending( *sd, idx, nd->u.autovend.vending[j].amount, PURCHASEMC_OVERWEIGHT );
			return;
		}

		//Check to see if cart/vend info is in sync.
		if( vending[j].amount > nd->u.autovend.items_cart[idx].amount )
			vending[j].amount = nd->u.autovend.items_cart[idx].amount;

		// if they try to add packets (example: get twice or more 2 apples if marchand has only 3 apples).
		// here, we check cumulative amounts
		if( vending[j].amount < amount ) {
			// send more quantity is not a hack (an other player can have buy items just before)
			clif_buyvending( *sd, idx, nd->u.autovend.vending[j].amount, PURCHASEMC_OUT_OF_STOCK );
			return;
		}

		vending[j].amount -= amount;

		switch( pc_checkadditem(sd, nd->u.autovend.items_cart[idx].nameid, amount) ) {
		case CHKADDITEM_EXIST:
			break;	//We'd add this item to the existing one (in buyers inventory)
		case CHKADDITEM_NEW:
			new_++;
			if (new_ > blank)
				return; //Buyer has no space in his inventory
			break;
		case CHKADDITEM_OVERAMOUNT:
			return; //too many items
		}
	}

	// [RomuloSM]: Extended Vending Message
	msg_vendor.dest_id = nd->u.autovend.char_id;
	msg_vendor.zeny = 0;
	safestrncpy(msg_vendor.send_name, "Server", NAME_LENGTH);
	safestrncpy(msg_vendor.title, msg_txt(vsd,1762), MAIL_TITLE_LENGTH);

	sprintf(output, msg_txt(vsd,1763), sd->status.name);
	stream << output << "\r\n";

	if( battle_config.extended_autovend_enable && nd->u.autovend.extended_vending ) {
		if(nd->u.autovend.extended_vending == battle_config.item_zeny || !nd->u.autovend.extended_vending) {
			pc_payzeny(sd, (int)z, LOG_TYPE_VENDING, nd->u.autovend.char_id);
			achievement_update_objective(sd, AG_SPEND_ZENY, 1, (int)z);
			total = z = vending_calc_tax(sd, z);
		}
		else if( nd->u.autovend.extended_vending == battle_config.item_cash ) {
			total = z;
			pc_paycash(sd, (int)z, 0, LOG_TYPE_VENDING);
		}
		else {
			total = z;
			pc_delitem_sub(*sd, nd->u.autovend.extended_vending, (int)z, 0, 6, LOG_TYPE_VENDING);
		}
	}
	else {
		pc_payzeny(sd, (int)z, LOG_TYPE_VENDING, nd->u.autovend.char_id);
		achievement_update_objective(sd, AG_SPEND_ZENY, 1, (int)z);
		total = z = vending_calc_tax(sd, z);
	}

	bool skip_msg = false;
	std::string item_stream;
	std::string more_tmp = msg_txt(vsd, 1765);

	for( i = 0; i < count; i++ ) {
		short amount = *(uint16*)(data + 4*i + 0);
		short idx    = *(uint16*)(data + 4*i + 2);
		idx -= 2;
		z = 0.; // zeny counter

		// vending item
		pc_additem(sd, &nd->u.autovend.items_cart[idx], amount, LOG_TYPE_VENDING);
		nd->u.autovend.vending[vend_list[i]].amount -= amount;
		z += ((double)nd->u.autovend.vending[vend_list[i]].value * (double)amount);

		if( nd->u.autovend.items_cart[idx].amount ) {
			if( Sql_Query( mmysql_handle, "UPDATE `%s` SET `amount` = %d WHERE `autovend_id` = %d and `index` = %d", autovend_items_table, nd->u.autovend.vending[vend_list[i]].amount, nd->id, vend_list[i] ) != SQL_SUCCESS ) {
				Sql_ShowDebug( mmysql_handle );
			}
		} else {
			if( Sql_Query( mmysql_handle, "DELETE FROM `%s` WHERE `autovend_id` = %d and `index` = %d", autovend_items_table, nd->id, vend_list[i] ) != SQL_SUCCESS ) {
				Sql_ShowDebug( mmysql_handle );
			}
		}

		// [RomuloSM]: Extended Vending
		t_itemid nameid = nd->u.autovend.items_cart[idx].nameid;

		autovend_delitem(nd, idx, amount);
		z = vending_calc_tax(sd, z);

		if( vsd ) {
			clif_vendingreport( *vsd, idx, amount, sd->status.char_id, (int32)z );

			//print buyer's name
			if( battle_config.buyer_name ) {
 				sprintf(output, msg_txt(sd,265), sd->status.name);
 				clif_messagecolor(vsd, color_table[COLOR_LIGHT_GREEN], output, false, SELF);
 			}
		}

		if( skip_msg )
			continue;

		// [RomuloSM]: Extended Vending
		if( battle_config.extended_autovend_enable && nd->u.autovend.extended_vending ) {
			memset(output, '\0', sizeof(output));

			if( battle_config.extended_autovend_enable )
				sprintf(output, msg_txt(vsd,1764), amount, (battle_config.extended_autovend_itemlink ? item_db.create_item_link_id(nameid).c_str() : itemdb_ename(nameid)), (int)z, nd->u.autovend.extended_vending ? (battle_config.extended_autovend_itemlink ? item_db.create_item_link_id(nd->u.autovend.extended_vending).c_str() : itemdb_ename(nd->u.autovend.extended_vending)) : "Zeny");
			else
				sprintf(output, msg_txt(vsd,1764), amount, (battle_config.extended_autovend_itemlink ? item_db.create_item_link_id(nameid).c_str() : itemdb_ename(nameid)), (int)z, "Zeny");

			sprintf(output, "%s\r\n", output);

			size_t msg_size = stream.str().length() + strlen(output) + item_stream.length();

			if (msg_size < (MAIL_BODY_LENGTH-more_tmp.length()) )
				item_stream.append(output);
			else {
				skip_msg = true;
				item_stream.append(more_tmp);
			}
		}
	}

	// [RomuloSM]: Extended Vending Messages
	stream << item_stream << "";
	stream << "\0";
	stream.str().resize(MAIL_BODY_LENGTH);
	safestrncpy( msg_vendor.body, const_cast<char*>(stream.str().c_str()), MAIL_BODY_LENGTH );

	msg_vendor.status = MAIL_NEW;
	msg_vendor.type = MAIL_INBOX_NORMAL;
	msg_vendor.timestamp = time(NULL);
	if(!intif_Mail_send( 0, &msg_vendor )){
		autovend_mail_db.push_back(msg_vendor);
	}

	vending_update_bank(nd->u.autovend.char_id, VENDING_BANK_SELL, nd->u.autovend.extended_vending, (int64)total);
	if( vsd && !vsd->state.autotrade )
		npc_event(vsd, "Vending System#bank::OnPayment", 0);

	// compact the vending list
	for( i = 0, cursor = 0; i < nd->u.autovend.vend_num; i++ ) {
		if( nd->u.autovend.vending[i].amount <= 0 )
			continue;

		if( cursor != i ) { // speedup
			nd->u.autovend.vending[cursor].index = nd->u.autovend.vending[i].index;
			nd->u.autovend.vending[cursor].amount = nd->u.autovend.vending[i].amount;
			nd->u.autovend.vending[cursor].value = nd->u.autovend.vending[i].value;
		}

		cursor++;
	}

	nd->u.autovend.vend_num = cursor;

	//Always save BOTH: customer (buyer) and vender
	if( save_settings&CHARSAVE_VENDING ) {
		chrif_save(sd, CSAVE_INVENTORY|CSAVE_CART);
	}

	// Colocar checagem de item
	if( nd->u.autovend.vend_num <= 0 )
		autovend_destroy(nd);
}

/**
* Start transaction
* @param sd : Player/Seller
* @param npc_id : Autovend Npc Id
* @param char_id : Autovend Char Id
* @param itemlist : List of sold items { <index>.W, <nameid>.W, <amount>.W }*
* @param count : Number of item on the itemlist
*/
void autovend_buyingstore_trade( map_session_data* sd, uint32 npc_id, uint32 char_id, const struct PACKET_CZ_REQ_TRADE_BUYING_STORE_sub* itemlist, unsigned int count ){
	//int zeny = 0;
	//unsigned int weight;
	//map_session_data* pl_sd;
	int zeny = 0;
	struct npc_data *nd = map_id2nd(npc_id);
	//map_session_data* vsd = NULL;

	nullpo_retv(sd);

	if( nd == nullptr || nd->subtype != NPCTYPE_AUTOVEND || nd->u.autovend.type != 1 ) {
		clif_buyingstore_trade_failed_seller(sd, BUYINGSTORE_TRADE_SELLER_FAILED, 0);
		return;
	}

	if( nd->u.autovend.char_id != char_id || nd->id != npc_id ) { // shop has changed
		clif_buyingstore_trade_failed_seller(sd, BUYINGSTORE_TRADE_SELLER_FAILED, 0);
		return;
	}

	if( !battle_config.feature_buying_store || pc_istrading(sd) )
	{// not allowed to sell
		clif_buyingstore_trade_failed_seller(sd, BUYINGSTORE_TRADE_SELLER_FAILED, 0);
		return;
	}

	if( !pc_can_give_items(sd) )
	{// custom: GM is not allowed to sell
		clif_messagecolor(sd, color_table[COLOR_RED], msg_txt(sd,246), false, SELF);
		clif_buyingstore_trade_failed_seller(sd, BUYINGSTORE_TRADE_SELLER_FAILED, 0);
		return;
	}

	if( count < 1 ) {
		clif_buyingstore_trade_failed_seller(sd, BUYINGSTORE_TRADE_SELLER_FAILED, 0);
		return;
	}

	if( count > MAIL_MAX_ITEM ) {
		char output[CHAT_SIZE_MAX-1];
		sprintf(output, msg_txt(sd,1984), MAIL_MAX_ITEM);
		clif_messagecolor(sd, color_table[COLOR_RED], output, false, SELF);
		clif_buyingstore_trade_failed_seller(sd, BUYINGSTORE_TRADE_SELLER_FAILED, 0);
		return;
	}

	if( !searchstore_queryremote(*sd, npc_id) && ( sd->m != nd->m || !check_distance_bl(sd, nd, AREA_SIZE) ) ) {
		clif_buyingstore_trade_failed_seller(sd, BUYINGSTORE_TRADE_SELLER_FAILED, 0);
		return; // shop too far away
	}

	searchstore_clearremote(*sd);

	// check item list
	for( int i = 0; i < count; i++ ){
		const struct PACKET_CZ_REQ_TRADE_BUYING_STORE_sub* item = &itemlist[i];

		// duplicate check. as the client does this too, only malicious intent should be caught here
		for( int k = 0; k < i; k++ ){
			// duplicate
			if( itemlist[k].index == item->index && k != i ){
				ShowWarning( "autovend_buyingstore_trade: Found duplicate item on selling list (prevnameid=%u, prevamount=%hu, nameid=%u, amount=%hu, account_id=%d, char_id=%d).\n", itemlist[k].itemId, itemlist[k].amount, item->itemId, item->amount, sd->status.account_id, sd->status.char_id );
				clif_buyingstore_trade_failed_seller( sd, BUYINGSTORE_TRADE_SELLER_FAILED, item->itemId );
				return;
			}
		}

		int index = item->index - 2; // TODO: clif::server_index

		if( item->amount <= 0 )
			return;

		// invalid input
		if( index < 0 || index >= ARRAYLENGTH( sd->inventory.u.items_inventory ) || sd->inventory_data[index] == NULL || sd->inventory.u.items_inventory[index].nameid != item->itemId || sd->inventory.u.items_inventory[index].amount < item->amount ){
			clif_buyingstore_trade_failed_seller( sd, BUYINGSTORE_TRADE_SELLER_FAILED, item->itemId );
			return;
		}

		// non-tradable item
		if( sd->inventory.u.items_inventory[index].expire_time || ( sd->inventory.u.items_inventory[index].bound && !pc_can_give_bounded_items( sd ) ) || memcmp( sd->inventory.u.items_inventory[index].card, buyingstore_blankslots, sizeof( buyingstore_blankslots ) ) ){
			clif_buyingstore_trade_failed_seller( sd, BUYINGSTORE_TRADE_SELLER_FAILED, item->itemId );
			return;
		}

		int listidx;
		for(int k = 0 ; k < nd->u.autovend.vend_num; k++){
			if(item->itemId == nd->u.autovend.vending[k].nameid){
				listidx = k;
				break;
			}
		}

		// items has been sell by anyone else
		if( nd->u.autovend.vending[listidx].amount <= 0 || nd->u.autovend.vending[listidx].amount < item->amount){
			clif_buyingstore_trade_failed_seller( sd, BUYINGSTORE_TRADE_SELLER_COUNT, item->itemId );
			return;
		}

		zeny += item->amount * nd->u.autovend.vending[listidx].amount;
	}

	nd->u.autovend.zenylimit -= zeny;

	struct mail_message msg_vendor = {};
	msg_vendor.dest_id = sd->status.char_id;
	msg_vendor.zeny = 0;
	safestrncpy( msg_vendor.send_name, msg_txt(sd,1983), NAME_LENGTH );
	safestrncpy( msg_vendor.title, msg_txt(sd,1958), MAIL_TITLE_LENGTH );

	msg_vendor.status = MAIL_NEW;
	msg_vendor.type = MAIL_INBOX_NORMAL;
	msg_vendor.timestamp = time( nullptr );

	struct mail_message msg_buyer = {};
	msg_buyer.dest_id = nd->u.autovend.char_id;
	safestrncpy( msg_buyer.send_name, msg_txt(nullptr,1982), NAME_LENGTH );
	safestrncpy( msg_buyer.title, msg_txt(nullptr,1959), MAIL_TITLE_LENGTH );

	msg_buyer.status = MAIL_NEW;
	msg_buyer.type = MAIL_INBOX_NORMAL;
	msg_buyer.timestamp = time( nullptr );

	char timestring[23];
	time_t curtime;
	time(&curtime);
	strftime(timestring, 22, msg_txt(sd,1976), localtime(&curtime));

	std::ostringstream stream;
	stream << msg_txt(nullptr,1968) << " " << timestring << "\r\n";
	stream << "\r\n" << msg_txt(nullptr,1965) << "\r\n";

	// process item list
	uint32 total_price = 0;
	std::shared_ptr<item_data> id = nullptr;
	for( int i = 0; i < count; i++ ){
		const struct PACKET_CZ_REQ_TRADE_BUYING_STORE_sub* item = &itemlist[i];

		int listidx;
		for(int k = 0 ; k < nd->u.autovend.vend_num; k++){
			if(item->itemId == nd->u.autovend.vending[k].nameid){
				listidx = k;
				break;
			}
		}

		int index = item->index - 2; // TODO: clif::server_index

		// move item
		memcpy(&msg_buyer.item[i],&sd->inventory.u.items_inventory[index],sizeof(struct item));
		msg_buyer.item[i].amount = item->amount;

		pc_delitem(sd, index, item->amount, 0, 0, LOG_TYPE_BUYING_STORE);
		nd->u.autovend.vending[listidx].amount -= item->amount;

		std::shared_ptr<item_data> id = item_db.find(item->itemId);

		stream << msg_txt(nullptr, 1970) << " " << (battle_config.extended_autovend_itemlink ? item_db.create_item_link(id).c_str() : itemdb_ename(id->nameid)) << "\r\n";

		if( battle_config.extended_autovend_enable && nd->u.autovend.extended_vending && nd->u.autovend.extended_vending != battle_config.item_zeny ) {
			id = item_db.find(nd->u.autovend.extended_vending);
			stream << msg_txt(nullptr, 1971) << " " << nd->u.autovend.vending[listidx].value << " " << (battle_config.extended_autovend_itemlink ? item_db.create_item_link(id).c_str() : itemdb_ename(id->nameid)) <<"\r\n";
			stream << msg_txt(nullptr, 1972) << " " << item->amount <<"\r\n";
			stream << msg_txt(nullptr, 1973) << " " << nd->u.autovend.vending[listidx].value * item->amount << " " << (battle_config.extended_autovend_itemlink ? item_db.create_item_link(id).c_str() : itemdb_ename(id->nameid)) << "\r\n";
		}
		else {
			stream << msg_txt(nullptr, 1971) << " " << nd->u.autovend.vending[listidx].value << "z\r\n";
			stream << msg_txt(nullptr, 1972) << " " << item->amount <<"\r\n";
			stream << msg_txt(nullptr, 1973) << " " << nd->u.autovend.vending[listidx].value * item->amount << "z\r\n";
		}

		stream << "\r\n";

		msg_vendor.zeny += item->amount * nd->u.autovend.vending[listidx].value;
		total_price += item->amount * nd->u.autovend.vending[listidx].value;
	}
	stream << "\0";

	// Save in Bank Item
	if( battle_config.extended_autovend_enable && nd->u.autovend.extended_vending ) {
		if( vending_update_bank(sd->status.char_id, VENDING_BANK_BUYINGSOTORE, nd->u.autovend.extended_vending, msg_vendor.zeny) ) {
			msg_vendor.zeny = 0;
			npc_event(sd, "Vending System#bank::OnPayment", 0);
		}
	}

	stream.str().resize(MAIL_BODY_LENGTH);
	safestrncpy( msg_vendor.body, const_cast<char*>(stream.str().c_str()), MAIL_BODY_LENGTH );
	if(!intif_Mail_send( 0, &msg_vendor )){
		autovend_mail_db.push_back(msg_vendor);
	}

	safestrncpy( msg_buyer.body, const_cast<char*>(stream.str().c_str()), MAIL_BODY_LENGTH );
	if(!intif_Mail_send( 0, &msg_buyer )){
		autovend_mail_db.push_back(msg_buyer);
	}

	bool remain_items = false;
	for( int i = 0; i < nd->u.autovend.vend_num; i++ ){
		if(nd->u.autovend.vending[i].amount > 0){
			remain_items = true;
			if( Sql_Query( mmysql_handle, "UPDATE `%s` SET `amount` = %d WHERE `autovend_id` = %d AND `index` = %d", autovend_items_table, nd->u.autovend.vending[i].amount, nd->id, nd->u.autovend.vending[i].index ) != SQL_SUCCESS ) {
				Sql_ShowDebug( mmysql_handle );
			}
		}
		else {
			if( Sql_Query( mmysql_handle, "DELETE FROM `%s` WHERE `autovend_id` = %d AND `index` = %d", autovend_items_table, nd->id, nd->u.autovend.vending[i].index ) != SQL_SUCCESS ) {
				Sql_ShowDebug( mmysql_handle );
			}
		}
	}

	//Always save BOTH: customer (buyer) and vender
	if( save_settings&CHARSAVE_VENDING )
		chrif_save(sd, CSAVE_INVENTORY|CSAVE_CART);

	if( !remain_items || nd->u.autovend.zenylimit <= 0 ){
		autovend_destroy(nd);
	}
	else {
		if( Sql_Query( mmysql_handle, "UPDATE `%s` SET `limit` = %d WHERE `autovend_id` = %d", autovend_table, nd->u.autovend.zenylimit, nd->id ) != SQL_SUCCESS ) {
			Sql_ShowDebug( mmysql_handle );
		}
	}

	return;
}

void autovend_item_back(struct npc_data* nd) {
	nullpo_retv(nd);

	struct mail_message msg_vendor = {};

	msg_vendor.dest_id = nd->u.autovend.char_id;
	safestrncpy( msg_vendor.send_name, msg_txt(nullptr,1956), NAME_LENGTH );
	safestrncpy( msg_vendor.title, msg_txt(nullptr,1957), MAIL_TITLE_LENGTH );

	msg_vendor.status = MAIL_NEW;
	msg_vendor.type = MAIL_INBOX_NORMAL;
	msg_vendor.timestamp = time( nullptr );

	char timestring[23];
	time_t curtime;
	time(&curtime);
	strftime(timestring, 22, msg_txt(nullptr,1976), localtime(&curtime));

	std::ostringstream stream;
	stream << msg_txt(nullptr,1969) << " " << timestring << "\r\n";
	stream << "\r\n" << msg_txt(nullptr,1965) << "\r\n\r\n";

	bool back_item = false;
	for (int i = 0, j = 0; i < nd->u.autovend.vend_num; i++) {
		if( nd->u.autovend.items_cart[i].amount <= 0 )
			continue;

		if (j >= MAIL_MAX_ITEM) {
			back_item = true;
			break;
		}
		
		memcpy(&msg_vendor.item[j],&nd->u.autovend.items_cart[i],sizeof(struct item));
		msg_vendor.item[j].amount = nd->u.autovend.items_cart[i].amount;

		stream << msg_txt(nullptr, 1966) << " " << (battle_config.extended_autovend_itemlink ? item_db.create_item_link_id(nd->u.autovend.items_cart[i].nameid).c_str() : itemdb_ename(nd->u.autovend.items_cart[i].nameid)) << "\r\n";
		stream << msg_txt(nullptr,1967) << " " << nd->u.autovend.items_cart[i].amount << "\r\n";
		
		nd->u.autovend.items_cart[i].amount = 0;
		j++;
	}

	if( nd->u.autovend.extended_vending ) {
		char output[1024];
		memset(output, '\0', sizeof(output));
		sprintf(output, msg_txt(nullptr, 1755), (battle_config.extended_autovend_itemlink ? item_db.create_item_link_id(nd->u.autovend.extended_vending).c_str() : itemdb_ename(nd->u.autovend.extended_vending)));
		stream << "\r\n" << output << "\r\n";
	}
	stream << "\0";

	stream.str().resize(MAIL_BODY_LENGTH);
	safestrncpy( msg_vendor.body, const_cast<char*>(stream.str().c_str()), MAIL_BODY_LENGTH );
	if(!intif_Mail_send( 0, &msg_vendor )){
		autovend_mail_db.push_back(msg_vendor);
	}

	if (back_item)
		autovend_item_back(nd);
}

void autovend_zeny_back(struct npc_data *nd) {
	nullpo_retv(nd);

	struct mail_message msg_buyer = {};

	msg_buyer.dest_id = nd->u.autovend.char_id;
	safestrncpy( msg_buyer.send_name, msg_txt(nullptr, 1956), NAME_LENGTH );
	safestrncpy( msg_buyer.title, msg_txt(nullptr, 1960), MAIL_TITLE_LENGTH );

	msg_buyer.status = MAIL_NEW;
	msg_buyer.type = MAIL_INBOX_NORMAL;
	msg_buyer.timestamp = time( nullptr );

	char timestring[23];
	time_t curtime;
	time(&curtime);
	strftime(timestring, 22, msg_txt(nullptr, 1976), localtime(&curtime));

	std::ostringstream stream;
	stream << msg_txt(nullptr, 1969) << " " << timestring << "\r\n";

	if( battle_config.extended_autovend_enable && nd->u.autovend.extended_vending ) {
		if( vending_update_bank(nd->u.autovend.char_id, VENDING_BANK_AUTOVEND, nd->u.autovend.extended_vending, nd->u.autovend.zenylimit) ) {
			map_session_data *sd = map_charid2sd(nd->u.autovend.char_id);
			if( sd ) {
				stream << "\r\n" << msg_txt(sd,1975) << " " << nd->u.autovend.zenylimit << " " << (battle_config.extended_autovend_itemlink ? item_db.create_item_link_id(nd->u.autovend.extended_vending).c_str() : itemdb_ename(nd->u.autovend.extended_vending)) << "\r\n";
				if( !sd->state.autotrade )
					npc_event(sd, "Vending System#bank::OnPayment", 0);
			}
			else
				stream << "\r\n" << msg_txt(nullptr,1975) << " " << nd->u.autovend.zenylimit << " " << (battle_config.extended_autovend_itemlink ? item_db.create_item_link_id(nd->u.autovend.extended_vending).c_str() : itemdb_ename(nd->u.autovend.extended_vending)) << "\r\n";
		}
		else {
			stream << "\r\n" << msg_txt(nullptr, 1975) << " " << nd->u.autovend.zenylimit << "z\r\n";
		}
		msg_buyer.zeny = 0;
	}
	else {
		msg_buyer.zeny = nd->u.autovend.zenylimit;
		stream << "\r\n" << msg_txt(nullptr, 1975) << " " << msg_buyer.zeny << "z\r\n";
	}
	
	stream << "\0";

	stream.str().resize(MAIL_BODY_LENGTH);
	safestrncpy( msg_buyer.body, const_cast<char*>(stream.str().c_str()), MAIL_BODY_LENGTH );
	if(!intif_Mail_send( 0, &msg_buyer )){
		autovend_mail_db.push_back(msg_buyer);
	}
}

/**
 * Searches for all items in a autovend, that match given ids, price and possible cards.
 * @param sd : The vender session to search into
 * @param s : parameter of the search (see s_search_store_search)
 * @param nd : npc data
 * @param type : type (0: vending / 1: buying)
 * @return Whether or not the search should be continued.
 */
bool autovend_searchall(map_session_data* sd, const struct s_search_store_search* s, const struct npc_data* nd, int16 type) {
	nullpo_retr(true, sd);
	nullpo_retr(true, nd);

	if( nd->u.autovend.type != type )
		return true;

	for( int j = 0; j < s->item_count; j++ ) {
		for( int i = 0; i < nd->u.autovend.vend_num; i++ ) {
			int index = nd->u.autovend.vending[i].index;
			if( nd->u.autovend.vending[i].nameid != s->itemlist[j].itemId || nd->u.autovend.vending[i].amount <= 0 )
				continue;

			if( s->min_price && nd->u.autovend.vending[i].value < s->min_price ) // too low price
				continue;

			if( s->max_price && s->max_price < sd->vending[i].value ) // too high price
				continue;

			if( s->card_count ) { // check cards
				if( itemdb_isspecial(nd->u.autovend.items_cart[index].card[0]) ) { // something, that is not a carded
					continue;
				}

				int c, cidx, slot = itemdb_slots(nd->u.autovend.items_cart[index].nameid);
				for( c = 0; c < slot && nd->u.autovend.items_cart[index].card[c]; c++ ) {
					ARR_FIND( 0, s->card_count, cidx, s->cardlist[cidx].itemId == nd->u.autovend.items_cart[index].card[c] );
					if( cidx != s->card_count ) { // found
						break;
					}
				}

				if( c == slot || !nd->u.autovend.items_cart[index].card[c] ) { // no card match
					continue;
				}
			}

			// Check if the result set is full
			if( s->search_sd->searchstore.items.size() >= (unsigned int)battle_config.searchstore_maxresults ){
				return false;
			}

			std::shared_ptr<s_search_store_info_item> ssitem = std::make_shared<s_search_store_info_item>();

			ssitem->store_id = nd->id;
			ssitem->account_id = nd->u.autovend.char_id;
			if( battle_config.extended_autovend_enable && nd->u.autovend.extended_vending ) {
				char out_msg[1024];
				std::shared_ptr<item_data> item = item_db.find(nd->u.autovend.extended_vending);
				memset(out_msg, '\0', sizeof(out_msg));
				strcat(strcat(strcat(strcat(out_msg, "["), item->ename.c_str()), "] "), nd->u.autovend.message);
				safestrncpy(ssitem->store_name, out_msg, sizeof(ssitem->store_name));
			}
			else
				safestrncpy( ssitem->store_name, nd->u.autovend.message, sizeof( ssitem->store_name ) );
			ssitem->nameid = nd->u.autovend.vending[i].nameid;
			ssitem->amount = nd->u.autovend.vending[i].amount;
			ssitem->price = nd->u.autovend.vending[i].value;
			for( int j = 0; j < MAX_SLOTS; j++ ){
				ssitem->card[j] = nd->u.autovend.items_cart[index].card[j];
			}
			ssitem->refine = nd->u.autovend.items_cart[index].refine;
			ssitem->enchantgrade = nd->u.autovend.items_cart[index].enchantgrade;

			s->search_sd->searchstore.items.push_back( ssitem );
		}
	}

	return true;
}

TIMER_FUNC(autovend_mail_queue){
	if(autovend_mail_db.size() > 0){
		for (auto it = autovend_mail_db.begin(); it != autovend_mail_db.end(); it++){
			// remove odd numbers
			if (intif_Mail_send( 0, &(*it) )){
				// Notice that the iterator is decremented after it is passed
				// to `erase()` but before `erase()` is executed
				autovend_mail_db.erase(it--);
			}
		}
	}

	add_timer(gettick() + 60000, autovend_mail_queue, 0, 0); // check queue every minute

	return 0;
}

/**
 * Close Autovend
 * @param nd : npc data
 * @return true success or false fail.
 */
bool autovend_click(map_session_data *sd, struct npc_data *nd) {
	nullpo_retr(false, sd);
	nullpo_retr(false, nd);

	if( nd->subtype != NPCTYPE_AUTOVEND )
		return false;

	if( nd->u.autovend.char_id == sd->status.char_id ) {
		struct npc_data *nd2 = npc_name2id("Autovend System#main");
		if( nd2 != nullptr ) {
			pc_close_npc(sd,1);
			run_script(nd2->u.scr.script, 0, sd->id, nd2->id);
			return true;
		}

		clif_messagecolor(sd, color_table[COLOR_RED], msg_txt(sd,1980), false, SELF);
		return false;
	}

	if( nd->u.autovend.account_id == sd->status.account_id ) {
		clif_messagecolor(sd, color_table[COLOR_RED], msg_txt(sd,1981), false, SELF);
		return false;
	}

	if( nd->u.autovend.type )
		clif_autovend_buyinglist(*sd, nd); //buyingstore_open(sd,nd->id);
	else
		autovend_vending_listreq(sd,nd->id);
	return true;
}

/**
 * Close Autovend
 * @param nd : npc data
 * @return true success or false fail.
 */
bool autovend_close(struct npc_data *nd) {
	nullpo_retr(false, nd);

	if( nd->subtype != NPCTYPE_AUTOVEND )
		return false;

	autovend_destroy(nd);
	return true;
}

int autovend_init(void) {
	// Create Temporary Struct Data
	if (Sql_Query(mmysql_handle,
		"SELECT `id`, `char_id`, `account_id`, `type`, `class`, `sex`, `map`, `x`, `y`,"
		"`title`, `hair`, `hair_color`, `body`, `body_direction`, `weapon`, `shield`, `head_top`, `head_mid`, `head_bottom`,"
		"`clothes_color`, `name`, `cart`, `limit`, `extended_vending_item` "
		"FROM `%s` ",
		autovend_table ) != SQL_SUCCESS )
	{
		Sql_ShowDebug(mmysql_handle);
		return 0;
	}

	std::vector<map_session_data *> autovend_db = {};
	while (SQL_SUCCESS == Sql_NextRow(mmysql_handle)) {
		size_t len;
		char* data;

#if AV_LOAD_MODE == 1
		map_session_data *sd = new map_session_data();

		Sql_GetData(mmysql_handle,  0, &data, NULL); sd->vender_id = atoi(data);
		Sql_GetData(mmysql_handle,  1, &data, NULL); sd->status.char_id = atoi(data);
		Sql_GetData(mmysql_handle,  2, &data, NULL); sd->status.account_id = atoi(data);
		Sql_GetData(mmysql_handle,  3, &data, NULL); sd->extended_vend.type = atoi(data);
		Sql_GetData(mmysql_handle,  4, &data, NULL); sd->vd.look[LOOK_BASE] = sd->status.class_ = atoi(data);
		Sql_GetData(mmysql_handle,  5, &data, NULL); sd->vd.sex = (data[0] == 'F') ? SEX_FEMALE : SEX_MALE;
		Sql_GetData(mmysql_handle,  6, &data, &len); sd->mapindex = mapindex_name2id(data); sd->m = map_mapindex2mapid(sd->mapindex);
		Sql_GetData(mmysql_handle,  7, &data, NULL); sd->x = atoi(data);
		Sql_GetData(mmysql_handle,  8, &data, NULL); sd->y = atoi(data);
		Sql_GetData(mmysql_handle,  9, &data, &len); safestrncpy(sd->message, data, zmin(len + 1, MESSAGE_SIZE));
		Sql_GetData(mmysql_handle, 10, &data, NULL); sd->vd.look[LOOK_HAIR] = atoi(data);
		Sql_GetData(mmysql_handle, 11, &data, NULL); sd->vd.look[LOOK_HAIR_COLOR] = atoi(data);
		Sql_GetData(mmysql_handle, 12, &data, NULL); sd->vd.look[LOOK_BODY2] = atoi(data);
		Sql_GetData(mmysql_handle, 13, &data, NULL); sd->ud.dir = atoi(data);
		Sql_GetData(mmysql_handle, 14, &data, NULL); sd->vd.look[LOOK_WEAPON] = atoi(data);
		Sql_GetData(mmysql_handle, 15, &data, NULL); sd->vd.look[LOOK_SHIELD] = atoi(data);
		Sql_GetData(mmysql_handle, 16, &data, NULL); sd->vd.look[LOOK_HEAD_TOP] = atoi(data);
		Sql_GetData(mmysql_handle, 17, &data, NULL); sd->vd.look[LOOK_HEAD_MID] = atoi(data);
		Sql_GetData(mmysql_handle, 18, &data, NULL); sd->vd.look[LOOK_HEAD_BOTTOM] = atoi(data);
		Sql_GetData(mmysql_handle, 19, &data, NULL); sd->vd.look[LOOK_CLOTHES_COLOR] = atoi(data);
		Sql_GetData(mmysql_handle, 20, &data, &len); safestrncpy(sd->status.name, data, NAME_LENGTH);
		Sql_GetData(mmysql_handle, 21, &data, NULL); sd->extended_vend.cartid = atoi(data);
		Sql_GetData(mmysql_handle, 22, &data, NULL); sd->buyingstore.zenylimit = atoi(data);
		Sql_GetData(mmysql_handle, 23, &data, NULL); sd->extended_vend.nameid = atoi(data);
		autovend_db.push_back(sd);
#endif
#if AV_LOAD_MODE == 2
		map_session_data sd = {};
		memset(&sd, 0, sizeof(map_session_data));
		memset(&sd.vd, 0, sizeof(view_data));
		memset(&sd.sc, 0, sizeof(status_change));

		Sql_GetData(mmysql_handle,  0, &data, NULL); sd.vender_id = atoi(data);
		Sql_GetData(mmysql_handle,  1, &data, NULL); sd.status.char_id = atoi(data);
		Sql_GetData(mmysql_handle,  2, &data, NULL); sd.status.account_id = atoi(data);
		Sql_GetData(mmysql_handle,  3, &data, NULL); sd.extended_vend.type = atoi(data);
		Sql_GetData(mmysql_handle,  4, &data, NULL); sd.vd.look[LOOK_BASE] = sd.status.class_ = atoi(data);
		Sql_GetData(mmysql_handle,  5, &data, NULL); sd.vd.sex = (data[0] == 'F') ? SEX_FEMALE : SEX_MALE;
		Sql_GetData(mmysql_handle,  6, &data, &len); sd.mapindex = mapindex_name2id(data); sd.m = map_mapindex2mapid(sd.mapindex);
		Sql_GetData(mmysql_handle,  7, &data, NULL); sd.x = atoi(data);
		Sql_GetData(mmysql_handle,  8, &data, NULL); sd.y = atoi(data);
		Sql_GetData(mmysql_handle,  9, &data, &len); safestrncpy(sd.message, data, zmin(len + 1, MESSAGE_SIZE));
		Sql_GetData(mmysql_handle, 10, &data, NULL); sd.vd.look[LOOK_HAIR] = atoi(data);
		Sql_GetData(mmysql_handle, 11, &data, NULL); sd.vd.look[LOOK_HAIR_COLOR] = atoi(data);
		Sql_GetData(mmysql_handle, 12, &data, NULL); sd.vd.look[LOOK_BODY2] = atoi(data);
		Sql_GetData(mmysql_handle, 13, &data, NULL); sd.ud.dir = atoi(data);
		Sql_GetData(mmysql_handle, 14, &data, NULL); sd.vd.look[LOOK_WEAPON] = atoi(data);
		Sql_GetData(mmysql_handle, 15, &data, NULL); sd.vd.look[LOOK_SHIELD] = atoi(data);
		Sql_GetData(mmysql_handle, 16, &data, NULL); sd.vd.look[LOOK_HEAD_TOP] = atoi(data);
		Sql_GetData(mmysql_handle, 17, &data, NULL); sd.vd.look[LOOK_HEAD_MID] = atoi(data);
		Sql_GetData(mmysql_handle, 18, &data, NULL); sd.vd.look[LOOK_HEAD_BOTTOM] = atoi(data);
		Sql_GetData(mmysql_handle, 19, &data, NULL); sd.vd.look[LOOK_CLOTHES_COLOR] = atoi(data);
		Sql_GetData(mmysql_handle, 20, &data, &len); safestrncpy(sd.status.name, data, NAME_LENGTH);
		Sql_GetData(mmysql_handle, 21, &data, NULL); sd.extended_vend.cartid = atoi(data);
		Sql_GetData(mmysql_handle, 22, &data, NULL); sd.buyingstore.zenylimit = atoi(data);
		Sql_GetData(mmysql_handle, 23, &data, NULL); sd.extended_vend.nameid = atoi(data);
		autovend_db.push_back(&sd);
#endif
#if AV_LOAD_MODE == 3
		map_session_data *sd = new map_session_data();

		Sql_GetData(mmysql_handle,  0, &data, NULL); sd->vender_id = atoi(data);
		Sql_GetData(mmysql_handle,  1, &data, NULL); sd->status.char_id = atoi(data);
		Sql_GetData(mmysql_handle,  2, &data, NULL); sd->status.account_id = atoi(data);
		Sql_GetData(mmysql_handle,  3, &data, NULL); sd->extended_vend.type = atoi(data);
		Sql_GetData(mmysql_handle,  4, &data, NULL); sd->vd.class_ = sd->status.class_ = atoi(data);
		Sql_GetData(mmysql_handle,  5, &data, NULL); sd->vd.sex = (data[0] == 'F') ? SEX_FEMALE : SEX_MALE;
		Sql_GetData(mmysql_handle,  6, &data, &len); sd->mapindex = mapindex_name2id(data); sd->bl.m = map_mapindex2mapid(sd->mapindex);
		Sql_GetData(mmysql_handle,  7, &data, NULL); sd->bl.x = atoi(data);
		Sql_GetData(mmysql_handle,  8, &data, NULL); sd->bl.y = atoi(data);
		Sql_GetData(mmysql_handle,  9, &data, &len); safestrncpy(sd->message, data, zmin(len + 1, MESSAGE_SIZE));
		Sql_GetData(mmysql_handle, 10, &data, NULL); sd->vd.hair_style = atoi(data);
		Sql_GetData(mmysql_handle, 11, &data, NULL); sd->vd.hair_color = atoi(data);
		Sql_GetData(mmysql_handle, 12, &data, NULL); sd->vd.body_style = atoi(data);
		Sql_GetData(mmysql_handle, 13, &data, NULL); sd->ud.dir = atoi(data);
		Sql_GetData(mmysql_handle, 14, &data, NULL); sd->vd.weapon = atoi(data);
		Sql_GetData(mmysql_handle, 15, &data, NULL); sd->vd.shield = atoi(data);
		Sql_GetData(mmysql_handle, 16, &data, NULL); sd->vd.head_top = atoi(data);
		Sql_GetData(mmysql_handle, 17, &data, NULL); sd->vd.head_mid = atoi(data);
		Sql_GetData(mmysql_handle, 18, &data, NULL); sd->vd.head_bottom = atoi(data);
		Sql_GetData(mmysql_handle, 19, &data, NULL); sd->vd.cloth_color = atoi(data);
		Sql_GetData(mmysql_handle, 20, &data, &len); safestrncpy(sd->status.name, data, NAME_LENGTH);
		Sql_GetData(mmysql_handle, 21, &data, NULL); sd->extended_vend.cartid = atoi(data);
		Sql_GetData(mmysql_handle, 22, &data, NULL); sd->buyingstore.zenylimit = atoi(data);
		Sql_GetData(mmysql_handle, 23, &data, NULL); sd->extended_vend.nameid = atoi(data);
		autovend_db.push_back(sd);
#endif
	}

	Sql_FreeResult(mmysql_handle);

	// Create Item Data
	for (auto& it : autovend_db){
		int item_count = 0;

		StringBuf buf;
		StringBuf_Init(&buf);
		StringBuf_Printf(&buf, "SELECT `nameid`, `amount`, `identify`, `refine`, `attribute`, `expire_time`, `bound`, `unique_id`, `enchantgrade`, `price`");
		for( int k = 0; k < MAX_SLOTS; ++k ) {
			StringBuf_Printf(&buf, ", `card%d`", k);
		}

		for( int k = 0; k < MAX_ITEM_RDM_OPT; ++k ) {
			StringBuf_Printf(&buf, ", `option_id%d`", k);
			StringBuf_Printf(&buf, ", `option_val%d`", k);
			StringBuf_Printf(&buf, ", `option_parm%d`", k);
		}

		StringBuf_Printf(&buf, "FROM `%s` WHERE autovend_id = %d", autovend_items_table, it->vender_id);

		if( Sql_QueryStr(mmysql_handle, StringBuf_Value(&buf)) != SQL_SUCCESS ) {
			Sql_ShowDebug(mmysql_handle);
			Sql_FreeResult(mmysql_handle);
			return 0;
		}

		int count = 0;
		while (SQL_SUCCESS == Sql_NextRow(mmysql_handle)) {
			char* data;
			struct item item;
			uint32 price;

			Sql_GetData(mmysql_handle, 0, &data, NULL); item.nameid = strtoul(data, nullptr, 10);
			Sql_GetData(mmysql_handle, 1, &data, NULL); item.amount = atoi(data);
			Sql_GetData(mmysql_handle, 2, &data, NULL); item.identify = atoi(data);
			Sql_GetData(mmysql_handle, 3, &data, NULL); item.refine = atoi(data);
			Sql_GetData(mmysql_handle, 4, &data, NULL); item.attribute = atoi(data);
			Sql_GetData(mmysql_handle, 5, &data, NULL); item.expire_time = strtoul(data, nullptr, 10);
			Sql_GetData(mmysql_handle, 6, &data, NULL); item.bound = atoi(data);
			Sql_GetData(mmysql_handle, 7, &data, NULL); item.unique_id = strtoull(data, nullptr, 10);;
			Sql_GetData(mmysql_handle, 8, &data, NULL); item.enchantgrade = atoi(data);
			Sql_GetData(mmysql_handle, 9, &data, NULL); price = atoi(data);

			for( int i = 0; i < MAX_SLOTS; ++i ){
				Sql_GetData(mmysql_handle, 9+i, &data, NULL);
				item.card[i] = atoi(data);
			}

			for( int i = 0; i < MAX_ITEM_RDM_OPT; ++i ) {
				Sql_GetData(mmysql_handle, 9+MAX_SLOTS+i*3, &data, NULL); item.option[i].id = atoi(data);
				Sql_GetData(mmysql_handle, 10+MAX_SLOTS+i*3, &data, NULL); item.option[i].value = atoi(data);
				Sql_GetData(mmysql_handle, 11+MAX_SLOTS+i*3, &data, NULL); item.option[i].param = atoi(data);
			}

			it->vending[count].index = count;
			it->vending[count].amount = item.amount;
			it->vending[count].value = price;
			memcpy(&it->cart.u.items_cart[count] , &item, sizeof(item));
			count++;
		}

		it->vend_num = count;

		Sql_FreeResult(mmysql_handle);
	}

	// Clear table
	if ( Sql_Query(mmysql_handle, "DELETE FROM `%s`", autovend_table ) != SQL_SUCCESS ) {
		Sql_ShowDebug(mmysql_handle);
	}

	if ( Sql_Query(mmysql_handle, "DELETE FROM `%s`", autovend_items_table) != SQL_SUCCESS ) {
		Sql_ShowDebug(mmysql_handle);
	}

	// Recreate Autovend
	for (auto& it : autovend_db){
		if (it->vend_num <= 0)
			continue;

		if( it->extended_vend.type )
			it->state.buyingstore = 1;
		else
			it->state.vending = 1;

		autovend_vending_create(it, true);
	}

	autovend_db.clear();

	ShowStatus("Done loading '" CL_WHITE "%d" CL_RESET "' autovend.\n", autovend_chars.size());

	npc_event_runall("OnAutoVendInit");

	return 1;
}

void do_init_autovend(void) {
	autovend_chars = {};
	autovend_accs = {};
	autovend_npcs = {};

	add_timer(gettick() + 60000, autovend_mail_queue, 0, 0); // check mail queue every minute in case something goes wrong with char server
}

void do_final_autovend(void) {
	autovend_chars.clear();
	autovend_accs.clear();
	autovend_npcs.clear();

	autovend_mail_db.clear();
}
