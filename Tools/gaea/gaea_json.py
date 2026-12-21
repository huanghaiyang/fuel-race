"""Minimal authoring helper for Gaea 2.3 .terrain (Newtonsoft JSON) projects.

Gaea 2.3 stores a project as a JSON graph: every node carries its own "$id" and ports
reference their owner via {"$ref": "<node $id>"}; an edge is stored on the *target* input
port as a "Record": {"From": <src node Id>, "To": <this node Id>, "FromPort": "Out", "ToPort": "<port name>"}.
Enum properties are serialised as their display-name string ("Add", "Medium", ...); property
keys are the display name with spaces stripped ("Dune Type" -> "DuneType").
"""
import json
import os
import uuid
import datetime


class GaeaProject:
    def __init__(self, template):
        """template: path to a Gaea 2.3-saved .terrain file used as the envelope skeleton."""
        with open(template, encoding='utf-8-sig') as f:
            self.doc = json.load(f)
        self._next = 5000
        self.terrain = self.doc['Assets']['$values'][0]['Terrain']
        self.terrain['Id'] = str(uuid.uuid4())
        self.terrain['Nodes'] = {'$id': self._id(), }
        self.terrain['Groups'] = {'$id': self._id()}
        self.terrain['Notes'] = {'$id': self._id()}
        self.terrain['Regions'] = {'$id': self._id(), '$values': []}
        self._first_node = True

    def _id(self):
        self._next += 1
        return str(self._next)

    # Extra port layouts observed from Gaea 2.3.1 nodes (name, Type, direction). "In" is always the primary input.
    PORT_LAYOUTS = {
        'Thermal2': [('AreaMask', 'In', 'in'), ('SedimentRemoval', 'In', 'in'), ('Wear', 'Out', 'out'), ('Deposits', 'Out', 'out')],
        'Erosion2': [('Precipitation', 'In', 'in'), ('Flow', 'Out', 'out'), ('Wear', 'Out', 'out'), ('Deposits', 'Out', 'out')],
        'SatMap': [],
        'SuperColor': [('Texture', 'In', 'in')],
        'MountainRange': [],
        'Combine': [],  # Gaea 2.3 chained inputs: pass extra_ports=[('Input2','In','in')] ... explicitly
        'File': [],
    }

    def node(self, node_id, ntype, props=None, inputs=None, export=None, name=None, prefix='QuadSpinner.Gaea.Nodes.',
             primary_in_type=None, extra_ports=None, pos=None):
        """Adds a node. inputs: dict port_name -> (src_id, src_port).
        extra_ports: override PORT_LAYOUTS[ntype] as list of (name, Type, 'in'|'out').
        export: dict(Filename=..., Format=..., Enabled=True). pos: (col, row) graph layout cell."""
        nid = self._id()
        inputs = inputs or {}
        props = dict(props or {})
        ports = []
        col, row = pos if pos is not None else (len(self.terrain['Nodes']) % 6, len(self.terrain['Nodes']) // 6)

        def add_port(pname, ptype, record=None, exporting=False):
            p = {'$id': self._id(), 'Name': pname, 'Type': ptype}
            if record:
                src_id, src_port = record
                p['Record'] = {'$id': self._id(), 'From': src_id, 'To': node_id, 'FromPort': src_port, 'ToPort': pname, 'IsValid': True}
            p['IsExporting'] = exporting
            p['Parent'] = {'$ref': nid}
            ports.append(p)

        add_port('In', primary_in_type or 'PrimaryIn', inputs.get('In'), exporting=True)
        node = {'$id': nid, '$type': prefix + ntype + ', Gaea.Nodes'}
        node.update(props)
        node['Id'] = node_id
        node['Name'] = name or ntype
        node['Position'] = {'$id': self._id(), 'X': 26000.0 + col * 260.0, 'Y': 26000.0 + row * 190.0}
        if export:
            node['SaveDefinition'] = {
                '$id': self._id(),
                'Node': node_id,
                'Filename': export.get('Filename', name or ntype),
                'Format': export.get('Format', 'PNG16'),
                'IsEnabled': export.get('Enabled', True),
                'DisabledInProfiles': {'$id': self._id(), '$values': []},
            }
        add_port('Out', 'PrimaryOut', exporting=True)
        layout = extra_ports if extra_ports is not None else self.PORT_LAYOUTS.get(ntype, [])
        for pname, ptype, direction in layout:
            add_port(pname, ptype, inputs.get(pname) if direction == 'in' else None, exporting=False)
        node['Ports'] = {'$id': self._id(), '$values': ports}
        node['Modifiers'] = {'$id': self._id(), '$values': []}
        self.terrain['Nodes'][str(node_id)] = node
        return node_id

    def finish(self, resolution=1024, bake=2048):
        bd = self.doc['Assets']['$values'][0]['BuildDefinition']
        bd['Resolution'] = resolution
        bd['BakeResolution'] = bake
        st = self.doc['Assets']['$values'][0]['State']
        st['BakeResolution'] = bake
        st['PreviewResolution'] = 1024
        now = datetime.datetime.utcnow().strftime('%Y-%m-%d %H:%M:%SZ')
        md = self.doc.get('Metadata', {})
        md['Version'] = '2.3.1.0'
        md['ModifiedVersion'] = '2.3.1.0'
        md['DateCreated'] = now
        md['DateLastSaved'] = now
        md['DateLastBuilt'] = now
        self.doc['Metadata'] = md
        return self.doc

    def save(self, path, resolution=1024, bake=2048):
        doc = self.finish(resolution, bake)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'w', encoding='utf-8') as f:
            json.dump(doc, f, indent=2)
        return path
