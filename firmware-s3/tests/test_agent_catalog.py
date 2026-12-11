import asyncio,json,sys,tempfile,unittest
from pathlib import Path
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from local_control import LocalControl,CATALOG
class CatalogControl(unittest.IsolatedAsyncioTestCase):
 async def test_all_catalog_agents_reach_authenticated_controller_contract(self):
  # Isolated producer store: never write synthetic task data to the live bridge.
  with tempfile.TemporaryDirectory() as temp,patch('local_control.STATE',Path(temp)):
   c=LocalControl()
   for a in CATALOG:
    await c.action('/api/agent-event',{'agent':a['id'],'id':'test','title':'测试任务','state':'working'})
    await c.action('/api/agent-event',{'agent':a['id'],'kind':'presence','running':True,'ttl':30})
    await c.action('/api/agent-event',{'agent':a['id'],'kind':'quota','windows':[{'remaining':37,'resetAt':1893456000}],'manualResets':2})
   state=json.loads((Path(temp)/'agent-events.json').read_text())
   self.assertEqual(len(state['tasks']),40);self.assertEqual(len(state['quotas']),40);self.assertEqual(len(state['presences']),40)
   for a in CATALOG:
    self.assertEqual(state['quotas'][a['id']]['windows'][0]['remaining'],37)
    self.assertEqual(state['quotas'][a['id']]['manualResets'],2)
   self.assertEqual(len((await c.action('/api/agents',{}))['agents']),40)
