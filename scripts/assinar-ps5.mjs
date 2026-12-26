// Assina os programas da PS5 e poe-nos em transferir/ para o site os servir.
//
//   node scripts/assinar-ps5.mjs --chave     cria a chave (uma so vez) e escreve payload/chave_publica.h
//   node scripts/assinar-ps5.mjs             assina vigia + app e copia-os (e o instalador) para transferir/
//
// A chave privada fica em dados/assinatura-ps5.pem (fora do git). GUARDA UMA COPIA: sem ela, as PS5 ja
// instaladas deixam de aceitar atualizacoes (teriam de voltar a correr o instalador).
// O que se assina: "conquistas\0<componente>\0<versao>\0" seguido do ficheiro inteiro (Ed25519).
import { createPrivateKey, createPublicKey, generateKeyPairSync, sign, verify } from "node:crypto";
import { copyFileSync, existsSync, mkdirSync, readFileSync, writeFileSync } from "node:fs";
import path from "node:path";

const raiz = path.resolve(import.meta.dirname, "..");
const CHAVE = process.env.CONQUISTAS_CHAVE_PS5 ?? path.join(raiz, "dados", "assinatura-ps5.pem");
const SAIDA = process.env.CONQUISTAS_TRANSFERIR ?? path.join(raiz, "transferir");
const H = path.join(raiz, "payload", "chave_publica.h");

const publicaBytes = (k) => createPublicKey(k).export({ format: "der", type: "spki" }).subarray(-32);

if (process.argv.includes("--chave")) {
  if (existsSync(CHAVE)) {
    console.log("a chave ja existe:", CHAVE, "(nao a substituo: as PS5 instaladas confiam nela)");
  } else {
    mkdirSync(path.dirname(CHAVE), { recursive: true });
    const { privateKey } = generateKeyPairSync("ed25519");
    writeFileSync(CHAVE, privateKey.export({ format: "pem", type: "pkcs8" }), { mode: 0o600 });
    console.log("chave nova em", CHAVE, "- guarda uma copia num sitio seguro");
  }
  const pub = publicaBytes(createPrivateKey(readFileSync(CHAVE)));
  const linhas = [];
  for (let i = 0; i < 32; i += 8) linhas.push("    " + [...pub.subarray(i, i + 8)].map((b) => "0x" + b.toString(16).padStart(2, "0")).join(", ") + ",");
  writeFileSync(H, `/* gerado por scripts/assinar-ps5.mjs --chave: chave publica Ed25519 das atualizacoes */\n#pragma once\nstatic const unsigned char CHAVE_PUBLICA[32] = {\n${linhas.join("\n")}\n};\n`);
  console.log("escrito", H);
  process.exit(0);
}

if (!existsSync(CHAVE)) { console.error("falta a chave: corre primeiro com --chave"); process.exit(1); }
const privada = createPrivateKey(readFileSync(CHAVE));
const pub = publicaBytes(privada);
// a chave publica compilada no vigia tem de ser esta
const h = readFileSync(H, "utf8");
const noH = Buffer.from([...h.matchAll(/0x([0-9a-f]{2})/g)].map((m) => parseInt(m[1], 16)));
if (!noH.equals(pub)) { console.error("payload/chave_publica.h nao corresponde a chave privada"); process.exit(1); }

const versoes = readFileSync(path.join(raiz, "payload", "versoes.h"), "utf8");
const versao = (nome) => Number(versoes.match(new RegExp(`#define ${nome} (\\d+)`))[1]);
const COMPONENTES = [
  { nome: "vigia", versao: versao("VIGIA_VERSAO"), origem: "payload/vigia-conquistas.elf" },
  { nome: "app", versao: versao("APP_VERSAO"), origem: "app-ps5/conquistas.elf" },
];

mkdirSync(SAIDA, { recursive: true });
const manifesto = {};
for (const c of COMPONENTES) {
  const corpo = readFileSync(path.join(raiz, c.origem));
  const cab = Buffer.from(`conquistas\0${c.nome}\0${c.versao}\0`);
  const msg = Buffer.concat([cab, corpo]);
  const assinatura = sign(null, msg, privada);
  if (!verify(null, msg, createPublicKey(privada), assinatura)) throw new Error("assinatura nao confere");
  copyFileSync(path.join(raiz, c.origem), path.join(SAIDA, `ps5-${c.nome}.elf`));
  manifesto[c.nome] = { versao: c.versao, tamanho: corpo.length, assinatura: assinatura.toString("hex") };
  console.log(`${c.nome} v${c.versao}: ${corpo.length} bytes assinados`);
}
const instalador = path.join(raiz, "payload", "instalar-conquistas.elf");
if (existsSync(instalador)) { copyFileSync(instalador, path.join(SAIDA, "instalar-conquistas.elf")); console.log("instalador copiado"); }
// firmware 14.xx (PS5 Pro com nexHEN): instalador sem o AppInstUtil (make instalador-14)
const instalador14 = path.join(raiz, "payload", "instalar-conquistas-14.elf");
if (existsSync(instalador14)) { copyFileSync(instalador14, path.join(SAIDA, "instalar-conquistas-14.elf")); console.log("instalador 14.xx copiado"); }
writeFileSync(path.join(SAIDA, "ps5-manifesto.json"), JSON.stringify(manifesto, null, 2) + "\n");
console.log("manifesto em", path.join(SAIDA, "ps5-manifesto.json"));
