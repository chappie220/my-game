// Offline Khronos validator. Pass the path to a local gltf-validator package.
const fs = require("node:fs/promises");
const path = require("node:path");
const validator = require(process.argv[2] ? path.resolve(process.argv[2]) : "gltf-validator");
const root = path.resolve(__dirname, "../assets/vehicles");

async function audit() {
    console.log("Khronos glTF Validator", validator.version());
    for (const name of ["electric_sedan.glb", "trail_suv.glb", "city_bus.glb"]) {
        const textures = new Set();
        const report = await validator.validateBytes(await fs.readFile(path.join(root, name)), {
            uri: name, format: "glb",
            externalResourceFunction: async uri => {
                if (!/^\.\.\/textures\/polyhaven\/[a-z_]+\/(albedo|normal|orm)\.png$/.test(uri))
                    throw new Error("Unexpected texture " + uri);
                textures.add(uri);
                return fs.readFile(path.join(root, uri));
            }
        });
        const {numErrors, numWarnings, numInfos, messages} = report.issues;
        console.log(name, {numErrors, numWarnings, numInfos, textures: textures.size});
        if (numErrors || numWarnings || !textures.size) {
            console.error(messages.filter(issue => issue.severity <= 1));
            process.exitCode = 1;
        }
    }
}
audit().catch(error => { console.error(error); process.exitCode = 1; });
