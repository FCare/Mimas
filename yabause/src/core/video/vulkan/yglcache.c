/*  Copyright 2005-2006 Guillaume Duhamel
 *  Copyright 2005-2006 Theo Berkau
 *  Copyright 2011-2015 Shinya Miyamoto(devmiyax)

    This file is part of Yabause.

    Yabause is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    Yabause is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with Yabause; if not, write to the Free Software
    Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301  USA
*/


#include "ygl.h"
#include "yui.h"
#include "vidshared.h"



static u32 YglgetHash(u64 addr)
{
  return ((addr>>4) & HASHSIZE);
}

static YglCacheHash * YglgetNewCash(YglTextureManager * tm) {

  YglCacheHash * rtn;

  if (tm->CashLink_index >= HASHSIZE * 2){
    printf("not enough cash");
    return NULL;
  }
  rtn = &tm->CashLink[tm->CashLink_index];
  tm->CashLink_index++;
  return rtn;
}


//////////////////////////////////////////////////////////////////////////////


//////////////////////////////////////////////////////////////////////////////

void YglCacheReset(YglTextureManager * tm) {
	memset(tm->HashTable, 0, sizeof(tm->HashTable));
	tm->CashLink_index = 0;
}

//////////////////////////////////////////////////////////////////////////////
