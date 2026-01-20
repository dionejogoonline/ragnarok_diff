// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL
// For more information, see LICENCE in the main folder

#ifndef	_VENDING_HPP_
#define	_VENDING_HPP_

#include <common/cbasetypes.hpp>
#include <common/db.hpp>
#include <common/mmo.hpp>

class map_session_data;
struct s_search_store_search;
struct s_autotrader;

struct s_vending {
	int16 index; /// cart index (return item data)
	int16 amount; ///amout of the item for vending
	uint32 value; ///at which price
};

DBMap * vending_getdb();
void do_final_vending(void);
void do_init_vending(void);
void do_init_vending_autotrade( void );
 
void vending_reopen( map_session_data& sd );
void vending_closevending(map_session_data* sd);
int8 vending_openvending( map_session_data& sd, const char* message, const uint8* data, int32 count, struct s_autotrader *at );
void vending_vendinglistreq(map_session_data* sd, int32 id);
void vending_purchasereq(map_session_data* sd, int32 aid, int32 uid, const uint8* data, int32 count);
bool vending_search( const map_session_data* sd, t_itemid nameid );
bool vending_searchall( const map_session_data* sd, const s_search_store_search* s );
double vending_calc_tax(map_session_data *sd, double zeny);
void vending_update(map_session_data &sd);

// [RomuloSM]: Extended Vending
enum e_vend_bank {
	VENDING_BANK_SELL = 0,
	VENDING_BANK_BUYINGSOTORE,
	VENDING_BANK_STALL_SELL,
	VENDING_BANK_STALL_BUYINGSTORE_OK,
	VENDING_BANK_STALL_BUYINGSTORE_FAIL,
	VENDING_BANK_AUTOVEND,
	//VENDING_BANK_AUTOVEND_SELL,
	//VENDING_BANK_AUTOVEND_BUYING
};

bool vending_update_bank(uint32 char_id, enum e_vend_bank type, t_itemid nameid, int64 value);

#endif /* _VENDING_HPP_ */
